#include "win32/custom_action/tip_dll_users.h"

// clang-format off
#include <windows.h>
#include <restartmanager.h>
#include <wil/resource.h>
// clang-format on

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "win32/custom_action/resource.h"

namespace mozc::win32 {
namespace {

struct DllUser {
  DWORD pid;
  std::wstring label;
  // Holding the handle prevents PID reuse between discovery and WM_CLOSE.
  wil::unique_handle application;
};

bool HasApplication(const std::vector<DllUser>& users) {
  return std::any_of(users.begin(), users.end(), [](const DllUser& user) {
    return static_cast<bool>(user.application);
  });
}

DllUser DescribeUser(const RM_PROCESS_INFO& info, DWORD session_id,
                     const std::wstring& windows_prefix) {
  const DWORD pid = info.Process.dwProcessId;
  DllUser user{pid, info.strAppName, {}};
  wil::unique_handle process(
      OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid));
  FILETIME start, exit, kernel, cpu;
  wchar_t image[32768];
  DWORD length = std::size(image);
  if (process && GetProcessTimes(process.get(), &start, &exit, &kernel, &cpu) &&
      CompareFileTime(&start, &info.Process.ProcessStartTime) == 0 &&
      QueryFullProcessImageNameW(process.get(), 0, image, &length)) {
    const std::wstring_view path(image, length);
    const std::wstring exe(path.substr(path.find_last_of(L'\\') + 1));
    if (user.label.empty() || _wcsicmp(user.label.c_str(), exe.c_str()) == 0) {
      user.label = exe;
    } else {
      user.label += L" (" + exe + L")";
    }
    BOOL critical = TRUE;
    DWORD application_session;
    if (pid != GetCurrentProcessId() &&
        ProcessIdToSessionId(pid, &application_session) &&
        application_session == session_id &&
        (info.ApplicationType == RmMainWindow ||
         info.ApplicationType == RmOtherWindow ||
         info.ApplicationType == RmConsole ||
         info.ApplicationType == RmUnknownApp) &&
        !windows_prefix.empty() &&
        _wcsnicmp(image, windows_prefix.c_str(), windows_prefix.size()) != 0 &&
        _wcsicmp(exe.c_str(), L"msiexec.exe") != 0 &&
        IsProcessCritical(process.get(), &critical) && !critical) {
      user.application = std::move(process);
    }
  }
  if (user.label.empty()) user.label = L"プロセス名不明";
  user.label = L"PID " + std::to_wstring(pid) +
               (user.application ? L"    " : L"    [終了対象外] ") + user.label;
  return user;
}

// Use a private, read-only Restart Manager query scoped to the two TIP files.
// Windows Installer owns its own Restart Manager session.
DWORD FindUsers(const std::wstring& directory, std::vector<DllUser>& users) {
  users.clear();
  if (directory.empty()) return ERROR_PATH_NOT_FOUND;
  std::wstring prefix = directory;
  if (prefix.back() != L'\\') prefix += L'\\';
  const std::wstring tip32 = prefix + L"mozc_tip32.dll";
  const std::wstring tip64 = prefix + L"mozc_tip64.dll";
  std::vector<LPCWSTR> files;
  for (const auto* path : {tip32.c_str(), tip64.c_str()}) {
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
      files.push_back(path);
    } else {
      const DWORD error = GetLastError();
      if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) {
        return error;
      }
    }
  }
  if (files.empty()) return ERROR_SUCCESS;

  DWORD session;
  wchar_t key[CCH_RM_SESSION_KEY + 1] = {};
  DWORD error = RmStartSession(&session, 0, key);
  if (error != ERROR_SUCCESS) return error;
  auto end_session = wil::scope_exit([&] { RmEndSession(session); });
  error = RmRegisterResources(session, static_cast<UINT>(files.size()),
                              files.data(), 0, nullptr, 0, nullptr);
  if (error != ERROR_SUCCESS) return error;

  std::vector<RM_PROCESS_INFO> entries(16);
  for (int attempt = 0; attempt < 5; ++attempt) {
    UINT count = static_cast<UINT>(entries.size()), needed = 0;
    DWORD reasons = 0;
    error = RmGetList(session, &needed, &count, entries.data(), &reasons);
    if (error == ERROR_MORE_DATA) {
      entries.resize(needed);
      continue;
    }
    if (error != ERROR_SUCCESS) return error;
    DWORD session_id;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &session_id)) {
      return GetLastError();
    }
    wchar_t windows[MAX_PATH];
    const UINT size = GetWindowsDirectoryW(windows, std::size(windows));
    const std::wstring windows_prefix =
        size && size < std::size(windows) ? std::wstring(windows) + L"\\" : L"";
    for (UINT i = 0; i < count; ++i) {
      users.push_back(DescribeUser(entries[i], session_id, windows_prefix));
    }
    return ERROR_SUCCESS;
  }
  return error;
}

BOOL CALLBACK RequestWindowClose(HWND window, LPARAM param) {
  if (IsWindowVisible(window) && IsWindowEnabled(window) &&
      !GetWindow(window, GW_OWNER)) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    const auto& users = *reinterpret_cast<const std::vector<DllUser>*>(param);
    for (const auto& user : users) {
      if (user.pid == pid && user.application &&
          WaitForSingleObject(user.application.get(), 0) == WAIT_TIMEOUT) {
        PostMessageW(window, WM_CLOSE, 0, 0);
        break;
      }
    }
  }
  return TRUE;
}

struct DialogState {
  const std::wstring& directory;
  std::vector<DllUser> users;
  DWORD error;
  bool requested = false;
};

void ShowUsers(HWND dialog, const DialogState& state) {
  if (state.error == ERROR_SUCCESS && state.users.empty()) {
    EndDialog(dialog, IDOK);
    return;
  }
  HWND list = GetDlgItem(dialog, IDC_TIP_USERS);
  SendMessageW(list, LB_RESETCONTENT, 0, 0);
  for (const auto& user : state.users) {
    SendMessageW(list, LB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>(user.label.c_str()));
  }
  const bool has_application = HasApplication(state.users);
  const bool can_request = !state.requested && has_application;
  SetDlgItemTextW(dialog, IDRETRY, can_request ? L"終了を依頼" : L"再確認");
  std::wstring message;
  if (state.error != ERROR_SUCCESS) {
    message = L"DLL の使用状況を確認できませんでした（エラー " +
              std::to_wstring(state.error) + L"）。「再確認」でやり直せます。";
  } else if (can_request) {
    message =
        L"次のアプリが Mozkey の DLL を使用しています。作業を保存してから"
        L"「終了を依頼」を選んでください。";
  } else if (!has_application) {
    message =
        L"一覧には終了対象外のプロセスだけが残っています。手動で終了せず、"
        L"「そのまま続行」を選べます。";
  } else {
    message =
        L"DLL "
        L"を使用中のアプリが残っています。保存を済ませ、閉じられないアプリは"
        L"タスク マネージャーで PID "
        L"を確認して「タスクの終了」を選び、「再確認」を"
        L"押してください。[終了対象外] のプロセスは終了しないでください。";
  }
  SetDlgItemTextW(dialog, IDC_TIP_INSTRUCTIONS, message.c_str());
}

INT_PTR CALLBACK DialogProc(HWND dialog, UINT msg, WPARAM wparam,
                            LPARAM lparam) {
  if (msg == WM_INITDIALOG) {
    SetWindowLongPtrW(dialog, DWLP_USER, lparam);
    ShowUsers(dialog, *reinterpret_cast<DialogState*>(lparam));
    return TRUE;
  }
  auto* state =
      reinterpret_cast<DialogState*>(GetWindowLongPtrW(dialog, DWLP_USER));
  if (!state) return FALSE;
  if (msg == WM_COMMAND && LOWORD(wparam) == IDRETRY) {
    // Refresh before sending: an application may already have released its DLL.
    auto shown = std::move(state->users);
    state->error = FindUsers(state->directory, state->users);
    if (!state->requested && state->error == ERROR_SUCCESS) {
      // Only contact applications that appeared as eligible in the prompt.
      std::erase_if(shown, [&](const DllUser& user) {
        return std::none_of(state->users.begin(), state->users.end(),
                            [&](const DllUser& current) {
                              return current.pid == user.pid &&
                                     current.application;
                            });
      });
      if (HasApplication(shown)) {
        state->requested = true;
        EnumWindows(RequestWindowClose, reinterpret_cast<LPARAM>(&shown));
        EnableWindow(GetDlgItem(dialog, IDRETRY), FALSE);
        SetDlgItemTextW(dialog, IDC_TIP_INSTRUCTIONS,
                        L"終了を依頼しました。アプリに保存の確認が表示されたら"
                        L"応答してください。");
        if (SetTimer(dialog, 1, 2000, nullptr)) return TRUE;
        state->error = FindUsers(state->directory, state->users);
      }
    }
  } else if (msg == WM_TIMER && wparam == 1) {
    KillTimer(dialog, 1);
    state->error = FindUsers(state->directory, state->users);
  } else if (msg == WM_CLOSE ||
             (msg == WM_COMMAND &&
              (LOWORD(wparam) == IDCANCEL || LOWORD(wparam) == IDIGNORE))) {
    EndDialog(dialog, msg == WM_CLOSE ? IDCANCEL : LOWORD(wparam));
    return TRUE;
  } else {
    return FALSE;
  }
  EnableWindow(GetDlgItem(dialog, IDRETRY), TRUE);
  ShowUsers(dialog, *state);
  return TRUE;
}

}  // namespace

UINT CheckTipDllUsersBeforeUpgrade(HMODULE module,
                                   const std::wstring& directory) {
  DialogState state{directory, {}, ERROR_SUCCESS};
  state.error = FindUsers(directory, state.users);
  if (state.error == ERROR_SUCCESS && state.users.empty()) return ERROR_SUCCESS;
  const INT_PTR result = DialogBoxParamW(
      module, MAKEINTRESOURCEW(IDD_TIP_DLL_USERS), GetActiveWindow(),
      DialogProc, reinterpret_cast<LPARAM>(&state));
  if (result == IDCANCEL) return ERROR_INSTALL_USEREXIT;
  return result == -1 ? ERROR_INSTALL_FAILURE : ERROR_SUCCESS;
}

}  // namespace mozc::win32
