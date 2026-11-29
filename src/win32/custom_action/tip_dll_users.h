#ifndef MOZC_WIN32_CUSTOM_ACTION_TIP_DLL_USERS_H_
#define MOZC_WIN32_CUSTOM_ACTION_TIP_DLL_USERS_H_

#include <windows.h>

#include <string>

namespace mozc::win32 {

UINT CheckTipDllUsersBeforeUpgrade(HMODULE module,
                                   const std::wstring& directory);

}  // namespace mozc::win32

#endif  // MOZC_WIN32_CUSTOM_ACTION_TIP_DLL_USERS_H_
