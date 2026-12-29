"""Launch only the test process on a shared or isolated Windows desktop."""
import ctypes as c
from ctypes import wintypes as w
import os
from pathlib import Path
import subprocess

user = c.WinDLL("user32", use_last_error=True)
kernel = c.WinDLL("kernel32", use_last_error=True)
user.CreateDesktopW.restype = w.HANDLE
user.SetThreadDesktop.argtypes = (w.HANDLE,)
kernel.WaitForSingleObject.argtypes = (w.HANDLE, w.DWORD)
kernel.GetExitCodeProcess.argtypes = (w.HANDLE, c.POINTER(w.DWORD))
kernel.CloseHandle.argtypes = (w.HANDLE,)
kernel.TerminateProcess.argtypes = (w.HANDLE, w.UINT)


class StartupInfo(c.Structure):
    _fields_ = [("size", w.DWORD), ("reserved", w.LPWSTR), ("desktop", w.LPWSTR), ("title", w.LPWSTR),
                ("layout", w.DWORD * 7), ("flags", w.DWORD), ("show", w.WORD), ("length", w.WORD),
                ("data", w.LPVOID), ("handles", w.HANDLE * 3)]


class Child(c.Structure):
    _fields_ = [("process", w.HANDLE), ("thread", w.HANDLE), ("pid", w.DWORD), ("tid", w.DWORD)]


desktop_name = "CorgiDeskTests-" + str(os.getpid())
desktop = None


def launch_viewer(program, env, *, activate=False):
    startup = subprocess.STARTUPINFO()
    if not activate:
        startup.dwFlags = subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 4  # SW_SHOWNOACTIVATE
    if os.environ.get("CORGIDESK_ISOLATED_UI") != "1":
        return subprocess.Popen([program], startupinfo=startup, env=env)

    # Keep native popup menus independent of the real pointer and foreground app.
    # One desktop per test process, released by Windows when the test exits.
    global desktop
    if not desktop:
        desktop = user.CreateDesktopW(desktop_name, None, None, 0, 0x10000000, None)
        if not desktop or not user.SetThreadDesktop(desktop):
            raise c.WinError(c.get_last_error())
    return PrivateViewer(Path(program).resolve(), env, startup)


class PrivateViewer:
    """CreateProcessW exposes lpDesktop, which Python's subprocess API omits."""
    def __init__(self, exe, env, startupinfo):
        if exe.name not in ("CorgiDesk.exe", "clipboard_fixture.exe"):
            raise ValueError("Expected a viewer test target")
        startup = StartupInfo(size=c.sizeof(StartupInfo), desktop=desktop_name,
                              flags=startupinfo.dwFlags, show=startupinfo.wShowWindow)
        child = Child()
        environment = c.create_unicode_buffer("".join(f"{k}={v}\0" for k, v in sorted(env.items())))
        if not kernel.CreateProcessW(str(exe), None, None, None, False, 0x400, environment, None,
                                     c.byref(startup), c.byref(child)):
            raise c.WinError(c.get_last_error())
        kernel.CloseHandle(child.thread)
        self.pid = child.pid
        self.handle = child.process
        self.code = None

    def _exited(self, milliseconds):
        result = kernel.WaitForSingleObject(self.handle, milliseconds)
        if result == 0x102:  # WAIT_TIMEOUT
            return False
        if result != 0:  # Only WAIT_OBJECT_0 indicates process exit.
            raise c.WinError(c.get_last_error())
        return True

    def poll(self):
        if self.handle and self._exited(0):
            exit_code = w.DWORD()
            if not kernel.GetExitCodeProcess(self.handle, c.byref(exit_code)):
                raise c.WinError(c.get_last_error())
            kernel.CloseHandle(self.handle)
            self.handle = None
            self.code = exit_code.value
        return self.code

    def wait(self, timeout=None):
        if self.handle and not self._exited(-1 if timeout is None else int(1000 * timeout)):
            raise TimeoutError('Timed out waiting for viewer')
        return self.poll()

    def kill(self):
        if self.handle and not kernel.TerminateProcess(self.handle, 1):
            error = c.get_last_error()
            # An already terminated process returns ERROR_ACCESS_DENIED.
            # Confirm exit so cleanup cannot mask the original test failure.
            if error == 5 and self.poll() is not None:
                return
            raise c.WinError(error)
