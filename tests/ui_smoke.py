"""Exercise only the window of the just-built viewer, using a local synthetic desktop."""
import ctypes as c
from ctypes import wintypes as w
import os
from pathlib import Path
import struct
import sys
import tempfile
import time
import winreg
import zlib
from contextlib import closing

from ui_viewer import launch_viewer
from apple_peer import request, reply
from loopback import events, handshake, listener, rect, secure_desktop, update

user = c.WinDLL("user32", use_last_error=True)
gdi = c.WinDLL("gdi32")
user.SetProcessDPIAware()
user.GetDlgItem.restype = w.HWND
user.GetWindow.restype = w.HWND
user.GetClassLongPtrW.argtypes = (w.HWND, c.c_int)
user.GetClassLongPtrW.restype = w.HICON
user.FindWindowExW.restype = w.HWND
user.FindWindowExW.argtypes = (w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR)
user.SendMessageW.argtypes = (w.HWND, w.UINT, w.WPARAM, w.LPARAM)
user.SendMessageW.restype = w.LPARAM
send = user.SendMessageW
WM_KEYDOWN, WM_KEYUP = 0x100, 0x101
WM_LBUTTONDOWN, WM_LBUTTONUP = 0x201, 0x202


def size(window):
    box = w.RECT()
    assert user.GetClientRect(window, c.byref(box))
    return box.right, box.bottom


def wait_for(check):
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        result = check()
        if result:
            return result
        time.sleep(0.02)
    raise TimeoutError(f"UI did not reach {check}")


def key(hwnd, code):
    send(hwnd, WM_KEYDOWN, code, 1)
    send(hwnd, WM_KEYUP, code, 1)


def fill(hwnd, value):
    text = c.create_unicode_buffer(value)
    assert send(hwnd, 0x0C, 0, c.addressof(text))  # WM_SETTEXT to the edit control


def mouse(hwnd, x, y):
    point = (y << 16) | x
    send(hwnd, WM_LBUTTONDOWN, 1, point)
    send(hwnd, WM_LBUTTONUP, 0, point)


HOME = {
    "tab_list": (636, 22),
    "guide": (304, 36),
    "about": (476, 36), "motion": (520, 36), "chime": (564, 36), "privacy": (620, 36),
    "language": (664, 36), "theme": (708, 36), "recent": (350, 109),
    "address": (55, 189), "reveal": (362, 345),
    "save_address": (40, 399), "save_username": (232, 399),
    "bandwidth": (637, 172), "performance": (790, 307), "clipboard": (780, 391),
    "read_only": (790, 433),
    "connect": (704, 514), "clear": (770, 109),
    "first": (545, 161), "second": (545, 211),
    "remove_first": (780, 161), "remove_second": (780, 211),
}


def home_point(window, control):
    # The form can be smaller than the monitor's DPI scale on short displays.
    scale = size(window)[0] / 840
    x, y = HOME[control]
    return round(x * scale), round(y * scale)


def home_click(window, control):
    mouse(window, *home_point(window, control))


def quiet_environment(folder):
    # Each integration test owns its temporary profile. Keep repeated logins quiet.
    root = Path(folder)
    profile = next((root / n for n in ("CorgiDesk", "KoalaDesk", "FrameFit") if (root / n).is_dir()),
                   root / "CorgiDesk")
    profile.mkdir(exist_ok=True)
    prefs = profile / "preferences.ini"
    if not prefs.exists():
        prefs.write_text("[Interface]\nChimes=0\n", encoding="ascii")
    return dict(os.environ, LOCALAPPDATA=folder)


def wait_for_desktop(window):
    # Both windows can be wide. The form disappears only after the first frame.
    wait_for(lambda: not user.IsWindowVisible(user.GetDlgItem(window, 101)))


def check_grouped_fields(window):
    width, height = size(window)
    assert width > height, "Account fields and session preferences should sit side by side"
    rows = []
    origin = w.POINT()
    assert user.ClientToScreen(window, c.byref(origin))
    for index in (101, 102, 103):
        rect = w.RECT()
        assert user.GetWindowRect(user.GetDlgItem(window, index), c.byref(rect))
        assert origin.x < rect.left < rect.right < origin.x + width / 2
        rows.append(rect)
    assert len({r.left for r in rows}) == 1, "Values should align down the form"
    assert rows[0].bottom < rows[1].top and rows[1].bottom < rows[2].top
    assert abs((rows[1].top - rows[0].top) - (rows[2].top - rows[1].top)) <= 1


def footer(window, name):
    width, height = size(window)
    pixel = snapshot(window, name)
    return b"".join(pixel(x, y) for y in range(round(height * 0.88), height, 2)
                    for x in range(0, width // 2, 2))


def check_profile_keys(window):
    home_click(window, "address")
    for _ in range(5):  # Username, password, reveal, remember address, profile (username disabled).
        key(window, 0x09)
    scale = size(window)[0] / 840

    def selected(name):
        time.sleep(0.1)
        pixel = snapshot(window, name)
        # The selected profile has a blue tint. Sample inside each tile away from the icon.
        def tint(i):
            b, _, r = pixel(round((478 + 117 * i) * scale), round(155 * scale))
            return b - r
        assert max(map(tint, range(3))) > 10
        return max(range(3), key=tint)

    assert selected("profile") == 0
    key(window, 0x27)
    assert selected("profile-right") == 1
    key(window, 0x25)
    assert selected("profile-left") == 0


def find_viewer(pid):
    window = None
    owner = w.DWORD()
    while True:
        window = user.FindWindowExW(None, window, "CorgiDeskViewer", None)
        if not window:
            return None
        if user.GetWindowThreadProcessId(window, c.byref(owner)) and owner.value == pid:
            return window


def snapshot(hwnd, name, frame=False):
    """Print the test process's window, never the screen or other windows."""
    width, height = size(hwnd)
    if frame:
        bounds = w.RECT()
        assert user.GetWindowRect(hwnd, c.byref(bounds))
        width, height = bounds.right - bounds.left, bounds.bottom - bounds.top
    dc = user.GetDC(hwnd)
    mem = gdi.CreateCompatibleDC(dc)
    bitmap = gdi.CreateCompatibleBitmap(dc, width, height)
    old = gdi.SelectObject(mem, bitmap)
    try:
        # Request a redirected paint under RDP and on inactive test desktops.
        # PW_RENDERFULLCONTENT can omit the Direct2D surface on both.
        native = user.GetDlgItem(hwnd, 8) or user.GetDlgItem(hwnd, 301)  # Title bar close or notice body
        flags = 0 if frame else 1
        if not native and os.environ.get("CORGIDESK_ISOLATED_UI") != "1" and not user.GetSystemMetrics(0x1000):
            flags |= 2
        assert user.PrintWindow(hwnd, mem, flags)
        gdi.SelectObject(mem, old)
        n = width * height * 4
        header = struct.pack("<IiiHHIIiiII", 40, width, -height, 1, 32, 0, n, 0, 0, 0, 0)
        pixels = c.create_string_buffer(n)
        assert gdi.GetDIBits(mem, bitmap, 0, height, pixels, header, 0)
        if len(sys.argv) > 2:
            folder = Path(sys.argv[2])
            folder.mkdir(exist_ok=True)
            (folder / (name + ".bmp")).write_bytes(
                struct.pack("<2sIHHI", b"BM", n + 54, 0, 0, 54) + header + pixels.raw)
        return lambda x, y: pixels[(y * width + x) * 4:(y * width + x) * 4 + 3]
    finally:
        gdi.DeleteObject(bitmap)
        gdi.DeleteDC(mem)
        user.ReleaseDC(hwnd, dc)


def lossless(x, y, w, h, pixels):
    data = zlib.compress(pixels, 2)
    return rect(x, y, w, h, 6, struct.pack(">I", len(data)) + data)


def desktop():
    # Four distinct corners make cropping and channel-order errors visible.
    colors = [0x3064CE, 0x169988, 0xEC8750, 0x5345A8]
    return update(*(lossless(i % 2 * 1920, i // 2 * 1080, 1920, 1080,
                             color.to_bytes(4, "little") * (1920 * 1080))
                    for i, color in enumerate(colors)))


BAR_HEIGHT = 54


def toolbar_point(window, control):
    width, _ = size(window)
    scale = user.GetDpiForWindow(window) / 96
    # Distance from the right edge in the icon, text and full toolbar layouts.
    offsets = {
        "disconnect": (129, 178, 200), "theme": (169, 252, 280),
        "full": (205, 296, 346), "read_only": (241, 340, 435),
        "clipboard": (277, 385, 527), "transfer": (313, 452, 621),
        "mac": (354, 534, 709), "original": (402, 606, 789),
        "fit": (441, 658, 844), "bigger": (480, 707, 895),
        "smaller": (508 if width / scale < 720 else 550, 783, 973),
    }
    layout = 0 if width / scale < 940 else 1 if width / scale < 1180 else 2
    return width - round(offsets[control][layout] * scale), round(BAR_HEIGHT / 2 * scale)


def screen_point(window, x, y):
    location = w.POINT(x, y)
    assert user.ClientToScreen(window, c.byref(location))
    return (location.y & 0xffff) << 16 | (location.x & 0xffff)


def check_frame(window, home=False):
    width, _ = size(window)
    bounds, origin = w.RECT(), w.POINT()
    assert user.GetWindowRect(window, c.byref(bounds))
    assert user.ClientToScreen(window, c.byref(origin))
    scale = width / 840 if home else user.GetDpiForWindow(window) / 96
    assert origin.y - bounds.top <= 8 * scale, "Unexpected separate Windows title row"
    y = round((36 if home else 27) * scale)
    button = 44 if home or width / scale >= 1180 else 40 if width / scale >= 940 else 34
    def hit(x):
        return send(window, 0x84, 0, screen_point(window, x, y))  # WM_NCHITTEST
    assert hit(round(80 * scale)) == 2, "The host or application title must be draggable"
    assert hit(width - round(button * 0.5 * scale)) == 20  # HTCLOSE
    assert hit(width - round(button * (1.5 if home else 2.5) * scale)) == 8  # HTMINBUTTON
    if home:
        for control in ("about", "motion", "chime", "privacy", "language", "theme"):
            assert hit(home_point(window, control)[0]) == 1, control
        return
    assert hit(width - round(button * 1.5 * scale)) == 9, "Expose the native maximize/snap target"
    for control in ("disconnect", "theme", "full", "read_only", "clipboard", "mac", "transfer", "fit"):
        assert hit(toolbar_point(window, control)[0]) == 1, control
    if not user.IsZoomed(window):
        assert send(window, 0x84, 0, screen_point(window, width // 2, 1)) == 12  # HTTOP


def check_window_actions(window):
    scale = user.GetDpiForWindow(window) / 96
    width, height = size(window)
    target = screen_point(window, round(84 * scale), round(25 * scale))
    send(window, 0xa3, 2, target)  # WM_NCLBUTTONDBLCLK on HTCAPTION
    wait_for(lambda: user.IsZoomed(window))
    time.sleep(0.2)
    snapshot(window, "maximized", frame=True)
    # Dragging off a caption button before releasing must cancel the action.
    width_max = size(window)[0]
    y = round(26 * scale)
    x = width_max - round(20 * scale)
    send(window, 0xa1, 20, screen_point(window, x, y))
    send(window, WM_LBUTTONUP, 0, (y << 16) | 10)
    assert user.IsWindow(window)
    x = width_max - round(66 * scale)
    send(window, 0xa1, 9, screen_point(window, x, y))
    send(window, WM_LBUTTONUP, 0, (y << 16) | x)
    wait_for(lambda: not user.IsZoomed(window) and size(window) == (width, height))
    x = width - round((110 if width / scale >= 1180 else 100 if width / scale >= 940 else 85) * scale)
    send(window, 0xa1, 8, screen_point(window, x, y))
    send(window, WM_LBUTTONUP, 0, (y << 16) | x)
    wait_for(lambda: user.IsIconic(window))
    send(window, 0x112, 0xf120, 0)  # WM_SYSCOMMAND, SC_RESTORE
    wait_for(lambda: not user.IsIconic(window) and size(window) == (width, height))
    time.sleep(0.15)


def post_button(window, control):
    context = control in ("motion", "theme")
    x, y = home_point(window, control) if context or control == "tab_list" else toolbar_point(window, control)
    point = (y << 16) | x
    user.PostMessageW(window, 0x204 if context else WM_LBUTTONDOWN, 2 if context else 1, point)
    user.PostMessageW(window, 0x205 if context else WM_LBUTTONUP, 0, point)


class GuiThreadInfo(c.Structure):
    _fields_ = [("cbSize", w.DWORD), ("flags", w.DWORD), ("active", w.HWND), ("focus", w.HWND),
                ("capture", w.HWND), ("menu_owner", w.HWND), ("move", w.HWND), ("caret", w.HWND),
                ("caret_rect", w.RECT)]


def menu_items(window, control, checked=False, restore_system=False, select=None, dark=None):
    # Only interact with the popup belonging to this test viewer.
    thread = user.GetWindowThreadProcessId(window, None)

    def popup():
        # A visible menu window alone doesn't tell us which thread is accepting menu input.
        info = GuiThreadInfo(cbSize=c.sizeof(GuiThreadInfo))
        assert user.GetGUIThreadInfo(thread, c.byref(info))
        if info.menu_owner != window or not info.flags & 0x10:  # GUI_POPUPMENUMODE
            return None
        handle = None
        while True:
            handle = user.FindWindowExW(None, handle, "#32768", None)
            if not handle:
                return None
            if user.GetWindowThreadProcessId(handle, None) == thread and user.IsWindowVisible(handle):
                return handle

    post_button(window, control)
    menu_window = wait_for(popup)
    try:
        menu = send(menu_window, 0x01e1, 0, 0)  # MN_GETHMENU
        count = user.GetMenuItemCount(menu)
        assert count > 0
        label = c.create_unicode_buffer(256)
        assert user.GetMenuStringW(menu, 0, label, len(label), 0x400), "Menu labels must stay accessible"
        if dark is not None:
            contrast = (w.DWORD * 4)(16)
            user.SystemParametersInfoW(0x42, c.sizeof(contrast), contrast, 0)  # SPI_GETHIGHCONTRAST
            if not contrast[1] & 1:
                pixel = snapshot(menu_window, f"menu-{control}-{'dark' if dark else 'light'}", frame=True)
                width, height = size(menu_window)
                assert (pixel(width - 10, height // 2)[2] < 100) == dark, "Popup must match the app theme"
        if restore_system:
            assert control in ("theme", "motion") and user.GetMenuItemID(menu, 0) == 1
            select = 1
        if select is not None:
            ids = [user.GetMenuItemID(menu, i) for i in range(count)]
            assert select in ids, (select, ids)
            assert user.GetMenuStringW(menu, select, label, len(label), 0)  # MF_BYCOMMAND

            def highlighted():
                for i, command in enumerate(ids):
                    flags = user.GetMenuState(menu, i, 0x400)
                    assert flags != -1, "Menu closed while selecting a command"
                    if flags & 0x80:  # MF_HILITE
                        return command
                return None

            # The mouse may already be over a menu item when the popup opens.
            current = highlighted()
            for _ in range(count):
                if current == select:
                    break
                assert user.PostMessageW(window, WM_KEYDOWN, 0x28, 1)
                def moved():
                    command = highlighted()
                    return command if command != current else None

                current = wait_for(moved)
            assert current == select, (current, select)
            assert user.PostMessageW(window, WM_KEYDOWN, 0x0d, 1)
            wait_for(lambda: not user.IsWindow(menu_window))
            return label.value
        return {user.GetMenuItemID(menu, i) for i in range(count)
                if not checked or user.GetMenuState(menu, i, 0x400) & 8}
    finally:
        if user.IsWindow(menu_window):
            user.PostMessageW(window, 0x1f, 0, 0)  # WM_CANCELMODE
            wait_for(lambda: not user.IsWindow(menu_window))


def owned_dialog(window, item):
    # The modal can be visible without being the last activated popup.
    def review():
        dialog = None
        while True:
            dialog = user.FindWindowExW(None, dialog, "#32770", None)
            if not dialog:
                return None
            if (user.GetWindow(dialog, 4) == window and user.IsWindowVisible(dialog)
                    and user.GetDlgItem(dialog, item)):  # GW_OWNER
                return dialog

    return wait_for(review)


def check_dialog(window, dialog, action=1, cancel=2):
    assert user.GetWindow(dialog, 4) == window and not user.IsWindowEnabled(window)
    close = user.GetDlgItem(dialog, 8)
    assert close and user.IsWindowVisible(close), "Missing title bar close button"
    assert value_of(close) in ("关闭", "Close")
    origin = w.POINT()
    assert user.ClientToScreen(dialog, c.byref(origin))
    width, height = size(dialog)

    def bounds(control):
        rect = w.RECT()
        assert user.GetWindowRect(control, c.byref(rect))
        assert origin.x <= rect.left < rect.right <= origin.x + width
        assert origin.y <= rect.top < rect.bottom <= origin.y + height
        return rect

    title_button = bounds(close)
    main = bounds(user.GetDlgItem(dialog, action))
    assert title_button.bottom < origin.y + height // 3 and main.top > origin.y + height * 2 // 3
    if cancel:
        secondary = bounds(user.GetDlgItem(dialog, cancel))
        assert secondary.right < main.left and secondary.top == main.top and secondary.bottom == main.bottom
    # Drag the header, never its close button. WM_NCHITTEST uses screen coordinates.
    def hit(x, y):
        return send(dialog, 0x84, 0, ((y & 0xffff) << 16) | (x & 0xffff))

    y = (title_button.top + title_button.bottom) // 2
    assert hit(origin.x + width // 2, y) == 2  # HTCAPTION
    assert hit((title_button.left + title_button.right) // 2, y) == 1  # HTCLIENT


def transfer_dialog(window):
    dialog = owned_dialog(window, 402)
    check_dialog(window, dialog)
    assert not user.GetWindowLongW(user.GetDlgItem(dialog, 402), -16) & 0x100000  # No horizontal bar
    for edit in (402, 403):
        assert not user.GetWindowLongW(user.GetDlgItem(dialog, edit), -16) & 0x800000  # WS_BORDER
    return dialog


def open_settings(window):
    post_button(window, "clipboard")
    dialog = owned_dialog(window, 211)
    check_dialog(window, dialog)
    return dialog


def value_of(hwnd):
    text = c.create_unicode_buffer(send(hwnd, 0x0E, 0, 0) + 1)  # WM_GETTEXTLENGTH
    send(hwnd, 0x0D, len(text), c.addressof(text))
    return text.value


def compact_toolbar(window, normal):
    # The security label and clipboard action must survive the minimum viewer width.
    rect = w.RECT()
    assert user.GetWindowRect(window, c.byref(rect))
    scale = user.GetDpiForWindow(window) / 96
    flags = 0x16  # SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE

    def status(sample, x_origin):
        return [sample(x, y) for x in range(round(x_origin * scale), round((x_origin + 100) * scale))
                for y in range(round(28 * scale), round(46 * scale))]

    def toggle(control, name):
        x, y = toolbar_point(window, control)
        mouse(window, x, y)
        time.sleep(0.1)
        return snapshot(window, name)

    for span, mode in ((680, "compact"), (960, "medium")):
        assert user.SetWindowPos(window, None, 0, 0, round(span * scale), round(460 * scale), flags)
        time.sleep(0.2)
        pixel = snapshot(window, "viewer-" + mode)
        check_frame(window)
        label = status(pixel, 10 if mode == "compact" else 54)
        def secure(rgb):
            b, g, r = rgb
            return g > 95 and g - r > 45 and g - b > 9
        assert sum(map(secure, label)) > 60, "Missing security status"
        assert any(map(secure, status(normal, 54)))
        switched = toggle("theme", "alternate-" + mode)
        assert switched(8, 8) != pixel(8, 8)
        assert sum(map(secure, status(switched, 10 if mode == "compact" else 54))) > 60
        assert toggle("theme", "restored-" + mode)(8, 8) == pixel(8, 8)
        host_x = round(80 * scale)
        send(window, 0x2a0, 2, screen_point(window, host_x, round(20 * scale)))  # WM_NCMOUSEHOVER
        time.sleep(0.1)
        details = snapshot(window, "details-" + mode)
        assert details(host_x, round(68 * scale)) != pixel(host_x, round(68 * scale))
        send(window, 0x2a2, 0, 0)  # WM_NCMOUSELEAVE
        x, y = toolbar_point(window, "original")
        sample = (x, y - round(12 * scale))
        original = toggle("original", "original-" + mode)
        assert original(*sample) != pixel(*sample), "1:1 should select actual size"
        smaller = toggle("smaller", "smaller-" + mode)
        assert smaller(*sample) == pixel(*sample), "Zoom out should leave actual size"
        bigger = toggle("bigger", "bigger-" + mode)
        assert bigger(*sample) == original(*sample), "Zooming back to 100% should light up 1:1"
        fit = toggle("fit", "fit-" + mode)
        assert fit(*sample) == pixel(*sample)
        x, y = toolbar_point(window, "read_only")
        sample = (x, y - round(12 * scale))
        locked = toggle("read_only", "readonly-" + mode)
        assert locked(*sample) != pixel(*sample), "View only needs a visible state"
        x, y = toolbar_point(window, "full")
        point = (y << 16) | x
        send(window, 0x2a1, 0, point)  # WM_MOUSEHOVER
        time.sleep(0.1)
        tip = snapshot(window, "tooltip-" + mode)
        assert tip(x, round(64 * scale)) != locked(x, round(64 * scale))
        send(window, 0x2a3, 0, 0)  # WM_MOUSELEAVE
        key(window, 0x79)
        dialog = open_settings(window)
        send(user.GetDlgItem(dialog, 2), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))
    assert user.SetWindowPos(window, None, 0, 0, rect.right - rect.left, rect.bottom - rect.top, flags)
    time.sleep(0.15)


def clipboard_settings(window):
    dialog = open_settings(window)
    field = lambda index: user.GetDlgItem(dialog, index)
    cancel, apply = w.RECT(), w.RECT()
    assert user.GetWindowRect(field(2), c.byref(cancel)) and user.GetWindowRect(field(1), c.byref(apply))
    assert cancel.right < apply.left, "The primary action belongs on the right"
    assert send(field(211), 0xf0, 0, 0) == 1
    assert send(field(205), 0xf0, 0, 0) == 1 and user.IsWindowEnabled(field(205))
    time.sleep(0.2)
    snapshot(dialog, "clipboard")
    send(field(211), 0xf5, 0, 0)
    assert not user.IsWindowEnabled(field(205))
    send(field(1), 0xf5, 0, 0)
    wait_for(lambda: not user.IsWindow(dialog))
    dialog = open_settings(window)
    assert send(field(211), 0xf0, 0, 0) == 0
    send(field(211), 0xf5, 0, 0)
    assert user.IsWindowEnabled(field(205))
    send(field(1), 0xf5, 0, 0)
    wait_for(lambda: not user.IsWindow(dialog))


def clipboard_request(window, peer):
    key(window, 0x75)  # F6
    peer.sendall(reply(request(peer), ""))  # Leave the system clipboard untouched.


def system_dark():
    path = r"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize"
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, path) as settings:
            return winreg.QueryValueEx(settings, "AppsUseLightTheme")[0] == 0
    except FileNotFoundError:
        return False


def check_language_icon(window):
    # Compare only the button. A translated form with the same globe fails this check.
    x, y = home_point(window, "language")
    radius = round(14 * size(window)[0] / 840)

    def icon(name):
        send(window, 0x2a3, 0, 0)  # WM_MOUSELEAVE
        time.sleep(0.28)
        pixel = snapshot(window, name)
        return b"".join(pixel(i, j) for i in range(x - radius, x + radius)
                        for j in range(y - radius, y + radius))

    original = icon("language-first")
    home_click(window, "language")
    assert icon("language-other") != original, "The language button must show the target language"
    home_click(window, "language")
    assert icon("language-back") == original, "Switching back must restore the first target"


def check_appearance(window, prefs):
    dark = system_dark()
    scale = size(window)[0] / 840
    name = "dark" if dark else "light"
    first = snapshot(window, "connect-" + name)
    assert (first(8, 8)[2] < 100) == dark, "Default theme should match Windows apps"
    assert menu_items(window, "theme", checked=True, dark=dark) == {1}
    home_click(window, "theme")
    time.sleep(0.15)
    other = snapshot(window, "connect-" + ("light" if dark else "dark"))
    for x, y in ((6, 6), (350, 189), (460, 106), (310, 535)):
        assert (other(round(x * scale), round(y * scale))[2] < 100) != dark
    assert menu_items(window, "theme", checked=True, dark=not dark) == {2 if dark else 3}
    home_click(window, "theme")
    assert menu_items(window, "motion", checked=True, dark=dark) == {1}
    home_click(window, "motion")
    mode = menu_items(window, "motion", checked=True)
    assert mode in ({2}, {3})
    home_click(window, "motion")
    assert menu_items(window, "motion", checked=True) == {2, 3} - mode
    assert "Theme=" in prefs.read_text(encoding="ascii")
    x, y = home_point(window, "theme")
    time.sleep(0.2)  # Let Windows restore the pointer after the popup has closed.
    send(window, 0x2a1, 0, (y << 16) | x)
    tip = snapshot(window, "theme-tip")
    assert tip(x, round(76 * scale)) != first(x, round(76 * scale))
    send(window, 0x2a3, 0, 0)
    for control in ("theme", "motion"):
        menu_items(window, control, restore_system=True)
        assert menu_items(window, control, checked=True) == {1}
    send(window, 0x1a, 0, 0)  # WM_SETTINGCHANGE
    assert snapshot(window, "follow-system")(8, 8) == first(8, 8)


def exercise(proc, server, settings):
    window = wait_for(lambda: find_viewer(proc.pid))
    field = lambda index: user.GetDlgItem(window, index)
    wait_for(lambda: field(101))
    time.sleep(0.3)
    assert user.IsWindowVisible(field(102)), "Mac username must be visible at launch"
    assert user.IsWindowVisible(field(103))
    assert value_of(window) == "CorgiDesk"
    assert user.GetClassLongPtrW(window, -14), "Missing application icon"  # GCLP_HICON
    snapshot(window, "connect-frame", frame=True)
    check_frame(window, home=True)
    check_grouped_fields(window)
    check_language_icon(window)
    normal = footer(window, "connect")
    assert menu_items(window, "motion") == {1, 2, 3}
    prefs = Path(settings) / "CorgiDesk" / "preferences.ini"
    check_appearance(window, prefs)
    home_click(window, "chime")
    assert prefs.is_file() and "Chimes=0" in prefs.read_text(encoding="ascii")
    time.sleep(0.15)
    snapshot(window, "sound-muted")
    check_profile_keys(window)
    fill(field(101), "127.0.0.1:" + str(server.getsockname()[1]))
    fill(field(103), "fixture-password")
    send(window, 0x111, 1, 0)
    assert user.IsWindowEnabled(field(103)), "Empty username must not initiate a connection"
    time.sleep(0.1)
    assert footer(window, "invalid") != normal
    fill(field(102), "desktop")
    time.sleep(0.1)
    assert footer(window, "filled") == normal, "Editing the username should clear the validation error"
    home_click(window, "connect")
    with closing(server.accept()[0]) as pending:
        wait_for(lambda: not user.IsWindowEnabled(field(103)))
        time.sleep(0.12)
        home_click(window, "connect")  # The primary action now cancels the pending login.
        assert not handshake(pending, "cancel", 0, 0)
        wait_for(lambda: user.IsWindowEnabled(field(103)))
        assert not send(field(103), 0x0E, 0, 0)
    fill(field(103), "fixture-password")
    home_click(window, "language")  # Also cover the other language in the viewer.
    home_click(window, "performance")
    home_click(window, "read_only")
    time.sleep(0.2)
    snapshot(window, "options-other")
    home_click(window, "performance")
    home_click(window, "read_only")
    time.sleep(0.1)
    home_click(window, "clipboard")
    time.sleep(0.2)
    x, y = home_point(window, "clipboard")
    active = snapshot(window, "before-connect")(x, y)
    home_click(window, "connect")
    time.sleep(0.12)
    assert snapshot(window, "started")(x, y) != active, "Unavailable controls need a disabled state"
    with closing(server.accept()[0]) as peer:
        peer = secure_desktop(peer, "mac", 3840, 2160, commands={31, 33}, clipboard=True,
                              password=b"fixture-password")
        peer.sendall(desktop())
        wait_for_desktop(window)
        time.sleep(0.3)
        assert value_of(window).endswith("  ·  CorgiDesk")
        snapshot(window, "viewer-frame", frame=True)
        check_frame(window)
        check_window_actions(window)
        compact_toolbar(window, snapshot(window, "viewer"))
        key(window, 0x79)  # View only prevents image transfers on an encrypted desktop.
        mouse(window, *toolbar_point(window, "transfer"))
        time.sleep(0.12)
        restricted = snapshot(window, "transfer-restricted")
        w, h = size(window)
        dpi = user.GetDpiForWindow(window) / 96
        y = h - round(60 * dpi)
        assert restricted(w // 2, y) != restricted(w // 2 + round(220 * dpi), y), "Keep notices compact"
        key(window, 0x79)
        clipboard_settings(window)
        clipboard_request(window, peer)
        key(window, 0x7A)  # F11
        time.sleep(0.25)
        width, height = size(window)
        assert send(window, 0x84, 0, screen_point(window, 80, 20)) == 1, "No title hit zones in fullscreen"
        scale = min(width / 3840, height / 2160)
        left = round((width - 3840 * scale) / 2) + 5
        top = round((height - 2160 * scale) / 2) + 5
        pixel = snapshot(window, "full")
        assert pixel(left, top) == bytes.fromhex("ce6430"), pixel(left, top)
        assert pixel(width - left, height - top) == bytes.fromhex("a84553")
        key(window, 0x79)  # F10 view only
        key(window, 0x75)  # F6 must not reach the server or touch the clipboard
        key(window, 0x76)
        mouse(window, left, top)
        key(window, 0x79)
        mouse(window, width // 2, height // 2)
        received = events(peer)
        # A hover or scroll can arrive under the pointer when entering full screen.
        # Only physical button presses and keys participate in this assertion.
        first = next(e for e in received if e[0] == "key" or (e[0] == "pointer" and e[1] & 7))
        assert first[1] == 1 and abs(first[2] - 1920) <= 2 and abs(first[3] - 1080) <= 2, first
        assert next(e for e in received if e[0] == "pointer")[1] == 0
        key(window, 0x25)  # Left arrow
        assert next(e for e in received if e[0] == "key") == ("key", 1, 0xff51)
        assert next(e for e in received if e[0] == "key") == ("key", 0, 0xff51)
        key(window, 0x11)  # Left Ctrl mapped to Command
        assert next(e for e in received if e[0] == "key") == ("key", 1, 0xffeb)
        assert next(e for e in received if e[0] == "key") == ("key", 0, 0xffeb)
        key(window, 0x78)  # F9 original size
        if width < 3840:
            send(window, 0x207, 16, (height // 2 << 16) | (width // 2))
            send(window, 0x200, 16, (8000 << 16) | 8000)
            send(window, 0x208, 0, (8000 << 16) | 8000)
            mouse(window, 1, 1)
            click = next(e for e in received if e[0] == "pointer" and e[1] == 1)
            assert click[2] == 1, click
        key(window, 0x77)  # F8 fit
        key(window, 0x7A)
        time.sleep(0.15)
        assert not user.GetWindowTextLengthW(field(103))
        normal_size = size(window)
        mouse(window, *toolbar_point(window, "full"))
        wait_for(lambda: size(window) != normal_size)
        key(window, 0x1B)
        wait_for(lambda: size(window) == normal_size)
        time.sleep(0.1)
        mouse(window, *toolbar_point(window, "disconnect"))
        wait_for(lambda: user.IsWindowVisible(field(101)))
    wait_for(lambda: user.IsWindowVisible(field(101)))
    assert value_of(window) == "CorgiDesk"
    check_frame(window, home=True)
    _, y = home_point(window, "language")
    x = size(window)[0] - round(22 * size(window)[0] / 840)
    send(window, 0xa1, 20, screen_point(window, x, y))
    send(window, WM_LBUTTONUP, 0, (y << 16) | x)
    assert proc.wait(timeout=4) == 0
    print("4K viewer smoke passed, including fit, fullscreen, read only, pan and input")


if __name__ == "__main__":
    with closing(listener()) as server, tempfile.TemporaryDirectory() as settings:
        process = launch_viewer(sys.argv[1], dict(os.environ, LOCALAPPDATA=settings))
        try:
            exercise(process, server, settings)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
