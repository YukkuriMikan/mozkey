"""Exercise the built Windows upgrade dialog with disposable DLLs and GUI apps.

Run with 64-bit Python on an interactive desktop:
  python tip_dll_users_integration_test.py <Mozc64.msi>
"""

import ctypes
from ctypes import wintypes
from contextlib import ExitStack
import multiprocessing
import os
from pathlib import Path
import shutil
import sys
import tempfile
import time


def extract_helper(package, output):
    msi = ctypes.windll.msi
    with ExitStack() as stack:
        db, view, record = (wintypes.UINT() for _ in range(3))
        assert msi.MsiOpenDatabaseW(package, None, ctypes.byref(db)) == 0
        stack.callback(msi.MsiCloseHandle, db)
        query = "SELECT `Data` FROM `Binary` WHERE `Name`='mozc_installer_helper.dll'"
        assert msi.MsiDatabaseOpenViewW(db, query, ctypes.byref(view)) == 0
        stack.callback(msi.MsiCloseHandle, view)
        assert msi.MsiViewExecute(view, 0) == 0
        assert msi.MsiViewFetch(view, ctypes.byref(record)) == 0
        stack.callback(msi.MsiCloseHandle, record)
        size = wintypes.DWORD(msi.MsiRecordDataSize(record, 1))
        assert size.value > 0
        data = ctypes.create_string_buffer(size.value)
        assert msi.MsiRecordReadStream(record, 1, data, ctypes.byref(size)) == 0
        assert size.value == len(data)
        output.write_bytes(data.raw)


def run_dialog(msi_path, helper, directory, hold_tip, pipe):
    msi = ctypes.windll.msi
    session = wintypes.UINT()
    # Open a package session without installing anything or applying machine state.
    assert msi.MsiOpenPackageExW(msi_path, 1, ctypes.byref(session)) == 0
    try:
        if hold_tip:
            own_tip = ctypes.WinDLL(str(Path(directory) / "mozc_tip32.dll"))
        assert msi.MsiSetPropertyW(session, "MozcDir", directory) == 0
        pipe.send(ctypes.WinDLL(helper).CheckTipDllUsers(session))
    finally:
        msi.MsiCloseHandle(session)


def hold_dll(path, cooperative, pipe):
    import tkinter

    root = tkinter.Tk()
    root.geometry("80x40+-20000+0")
    module = ctypes.WinDLL(path)

    def close():
        pipe.send("WM_CLOSE")
        if cooperative:
            root.destroy()

    def poll():
        if pipe.poll() and pipe.recv() == "exit":
            root.destroy()
        else:
            root.after(30, poll)

    root.protocol("WM_DELETE_WINDOW", close)
    root.update()
    pipe.send(module._handle)
    root.after(30, poll)
    root.mainloop()


def launch(stack, target, *args):
    parent, child = multiprocessing.Pipe()
    proc = multiprocessing.Process(target=target, args=(*args, child))
    proc.start()
    child.close()
    stack.callback(parent.close)

    def cleanup():
        if proc.is_alive():
            proc.terminate()  # Only this test's own child.
        proc.join(5)

    stack.callback(cleanup)
    return proc, parent


def wait_for(predicate):
    deadline = time.monotonic() + 30
    while time.monotonic() < deadline:
        result = predicate()
        if result:
            return result
        time.sleep(0.05)
    raise AssertionError(f"Timed out waiting for {predicate}")


def receive(pipe):
    wait_for(pipe.poll)
    return pipe.recv()


class Dialog:
    def __init__(self, pid):
        self.ui = ctypes.windll.user32
        self.ui.FindWindowExW.restype = wintypes.HWND
        self.ui.GetDlgItem.restype = wintypes.HWND
        self.ui.SendMessageW.argtypes = (
            wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM)

        def find():
            last = None
            while True:
                hwnd = self.ui.FindWindowExW(None, wintypes.HWND(last),
                                             "#32770", "Mozkey の更新")
                if not hwnd:
                    return None
                owner = wintypes.DWORD()
                self.ui.GetWindowThreadProcessId(wintypes.HWND(hwnd), ctypes.byref(owner))
                if owner.value == pid and self.ui.IsWindowVisible(wintypes.HWND(hwnd)):
                    return wintypes.HWND(hwnd)
                last = hwnd

        self.hwnd = wait_for(find)

    def click(self, control):
        self.ui.PostMessageW(self.hwnd, 0x0111, control, 0)  # WM_COMMAND

    def button_text(self):
        buf = ctypes.create_unicode_buffer(32)
        self.ui.GetDlgItemTextW(self.hwnd, 4, buf, len(buf))
        return buf.value

    def rows(self):
        box = self.ui.GetDlgItem(self.hwnd, 1002)
        send = self.ui.SendMessageW
        rows = []
        for index in range(send(box, 0x018B, 0, 0)):  # LB_GETCOUNT
            length = send(box, 0x018A, index, 0)  # LB_GETTEXTLEN
            assert length >= 0
            buf = ctypes.create_unicode_buffer(length + 1)
            assert send(box, 0x0189, index, ctypes.addressof(buf)) >= 0  # LB_GETTEXT
            rows.append(buf.value)
        return rows


def verify(msi):
    with tempfile.TemporaryDirectory() as temp, ExitStack() as stack:
        directory = Path(temp)
        helper = directory / "custom_action.dll"
        extract_helper(msi, helper)
        unrelated = directory / "unrelated"
        unrelated.mkdir()

        def holder(folder, name, cooperative):
            path = folder / name
            shutil.copyfile(Path(os.environ["SystemRoot"]) / "System32/version.dll", path)
            proc, pipe = launch(stack, hold_dll, str(path), cooperative)
            assert receive(pipe)
            return proc, pipe

        def start(hold_tip=False):
            return launch(stack, run_dialog, msi, str(helper), str(directory), hold_tip)

        def pids(dialog):
            return {int(row.split()[1]) for row in dialog.rows()}

        _, other = holder(unrelated, "mozc_tip64.dll", True)
        _, result = start()
        assert receive(result) == 0  # No installed DLLs.
        accept, accepted = holder(directory, "mozc_tip32.dll", True)
        refuse, refused = holder(directory, "mozc_tip64.dll", False)
        expected = {accept.pid, refuse.pid}
        for button, code in ((2, 1602), (5, 0)):  # IDCANCEL, IDIGNORE
            proc, result = start()
            dialog = Dialog(proc.pid)
            assert pids(dialog) == expected
            dialog.click(button)
            assert receive(result) == code
            assert not accepted.poll() and not refused.poll()

        proc, result = start()
        dialog = Dialog(proc.pid)
        assert dialog.button_text() == "終了を依頼" and pids(dialog) == expected, (
            ascii(dialog.button_text()), ascii(dialog.rows()))
        dialog.click(4)
        assert receive(accepted) == receive(refused) == "WM_CLOSE"
        wait_for(lambda: dialog.button_text() == "再確認")
        assert pids(dialog) == {refuse.pid}
        dialog.click(4)
        assert not refused.poll(1) and not result.poll()
        refused.send("exit")
        refuse.join(5)
        dialog.click(4)
        assert receive(result) == 0
        assert not other.poll()
        _, result = start()
        assert receive(result) == 0  # Both DLL files exist, neither is in use.

        proc, result = start(hold_tip=True)
        dialog = Dialog(proc.pid)
        assert pids(dialog) == {proc.pid} and "[終了対象外]" in dialog.rows()[0]
        assert dialog.button_text() == "再確認"
        dialog.click(5)
        assert receive(result) == 0
        proc.join(5)

        # A new holder must never receive a request approved for a previous holder.
        old, old_pipe = holder(directory, "mozc_tip32.dll", True)
        proc, result = start()
        dialog = Dialog(proc.pid)
        assert pids(dialog) == {old.pid}
        old_pipe.send("exit")
        old.join(5)
        new, new_pipe = holder(directory, "mozc_tip64.dll", True)
        dialog.click(4)
        wait_for(lambda: pids(dialog) == {new.pid})
        assert not new_pipe.poll() and not result.poll()
        dialog.click(2)
        assert receive(result) == 1602


if __name__ == "__main__":
    verify(str(Path(sys.argv[1]).resolve(strict=True)))
    print("Passed: exact paths, no locks, cancel, continue, graceful close, residual PID,"
          " retry, protected process, and changed holders.")
