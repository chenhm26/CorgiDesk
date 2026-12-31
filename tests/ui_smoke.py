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
user.GetAncestor.argtypes = (w.HWND, w.UINT)
user.GetAncestor.restype = w.HWND
user.GetSubMenu.restype = w.HMENU
user.GetSubMenu.argtypes = (w.HMENU, c.c_int)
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


def wait_for(check, *, retry_on=()):
    deadline = time.monotonic() + 8
    last_error = None
    while time.monotonic() < deadline:
        try:
            result = check()
        except retry_on as error:
            last_error = error
        else:
            last_error = None
            if result:
                return result
        time.sleep(0.02)
    if last_error is not None:
        raise last_error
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
    "login_options": (705, 398), "my_macs": (82, 110),
    "refresh_macs": (257, 98),
    "review_saved": (736, 438), "review_manual": (264, 154),
    "device_more": (765, 216), "device_context": (139, 216),
    "tab_list": (636, 22),
    "guide": (431, 36), "devices": (322, 36), "add": (244, 36),
    "settings": (531, 36), "help": (607, 36), "language": (691, 36), "keyboard_info": (790, 429),
    "recent": (350, 109),
    "address": (55, 189), "reveal": (362, 345),
    "save_address": (40, 399), "save_username": (232, 399),
    "standard": (530, 147), "virtual_display": (723, 147),
    "customize": (765, 108), "use_auto": (753, 195), "balanced": (585, 231),
    "tcp_virtual": (601, 189), "performance": (747, 189), "bandwidth": (662, 231),
    "clipboard": (476, 391), "read_only": (476, 350), "mac_keys": (476, 430), "shared_keys": (709, 391),
    "connect": (704, 514), "clear": (770, 109),
    "first": (545, 161), "second": (545, 211),
    "remove_first": (780, 161), "remove_second": (780, 211),
}


def mac_list_visible(window):
    address = user.GetDlgItem(window, 101)
    rect = w.RECT()
    if not address or not user.IsWindowVisible(address) or not user.GetWindowRect(address, c.byref(rect)):
        return False
    point = w.POINT(rect.left, rect.top)
    assert user.ScreenToClient(window, c.byref(point))
    return point.x > size(window)[0] / 2


def login_options(window):
    if mac_list_visible(window):
        paint_controls(window)
        home_click(window, "login_options")
        wait_for(lambda: not mac_list_visible(window))


def home_point(window, control):
    # The form can be smaller than the monitor's DPI scale on short displays.
    scale = size(window)[0] / 840
    x, y = HOME[control]
    # A short work area clips the body. Ask Windows whether the Close button
    # extends to y=58 (plain 72-high header) or ends at y=44 (tab strip).
    caption = screen_point(window, round(820 * scale), round(58 * scale))
    if control != "tab_list" and send(window, 0x84, 0, caption) != 20:  # WM_NCHITTEST / HTCLOSE
        y += 44
        if control in ("settings", "help", "language", "guide", "devices"):
            x += 71
    return round(x * scale), round(y * scale)


def switch_language(window):
    current = menu_items(window, "language", checked=True)
    assert len(current) == 1
    chinese = c.windll.kernel32.GetUserDefaultUILanguage() & 0x3ff == 4
    menu_items(window, "language", select=(510 if chinese else 509) if current == {508} else 508)
    time.sleep(0.08)


def home_click(window, control):
    if control == "language":
        return switch_language(window)
    if control == "chime":
        return menu_items(window, "settings", select=507)
    mouse(window, *home_point(window, control))


def saved_preferences(prefs, key, enabled):
    # The menu closes before WritePrivateProfileStringW releases the INI file.
    # A rejected read must not hide a failed write or a stale setting.
    def read_change():
        lines = prefs.read_text(encoding="ascii").splitlines()
        return lines if f"{key}={int(enabled)}" in lines else None

    return wait_for(read_change, retry_on=(FileNotFoundError, PermissionError))


def wait_for_chimes(prefs, enabled):
    saved_preferences(prefs, "Chimes", enabled)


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


def paint_controls(window):
    # The viewer rebuilds its clickable regions in WM_PAINT. A child edit can
    # change visibility before that paint runs, especially on a busy desktop.
    assert user.RedrawWindow(window, None, None, 0x101)  # RDW_INVALIDATE | RDW_UPDATENOW


def wait_for_desktop(window):
    # Both windows can be wide. The form disappears only after the first frame.
    wait_for(lambda: not user.IsWindowVisible(user.GetDlgItem(window, 101)))
    paint_controls(window)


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
    # Compare the status text independently of the animated icon at its left.
    return b"".join(pixel(x, y) for y in range(round(height * 0.88), height, 2)
                    for x in range(round(width * 60 / 840), width // 2, 2))


def check_short_form(window):
    # Simulate a short work area without changing the Windows display, DPI or font settings.
    width, height = size(window)
    frame = w.RECT()
    assert user.GetWindowRect(window, c.byref(frame))
    scale = width / 840
    crop = round(144 * scale)
    def resize(delta):
        assert user.SetWindowPos(window, 0, 0, 0, frame.right - frame.left,
                                 frame.bottom - frame.top - delta, 0x0002 | 0x0004 | 0x0010)
        time.sleep(0.12)
    def password_top():
        box = w.RECT()
        assert user.GetWindowRect(user.GetDlgItem(window, 103), c.byref(box))
        return box.top
    def primary(name):
        pixel = snapshot(window, name)
        x, y = round(614 * scale), size(window)[1] - round(40 * scale)
        b, _, r = pixel(x, y)
        assert b - r > 90, "The primary action must remain at the bottom"
        return pixel(x, y)

    def brand(name):
        pixel = snapshot(window, name)
        return b"".join(pixel(x, y) for y in range(round(10 * scale), round(70 * scale))
                        for x in range(round(78 * scale), round(200 * scale)))
    before = password_top()
    heading = brand(None)
    try:
        resize(crop)
        original = primary("home-short")
        key(window, 0x22)
        assert password_top() == before - crop
        assert primary("home-short-end") == original
        assert heading == brand(None), "The scrolled address edit must not paint over the title"
        resize(round(120 * scale))
        assert heading == brand("home-short-edge"), "Partly clipped edits must stay in the body"
        resize(crop)
        point = screen_point(window, round(470 * scale), round(190 * scale))
        for _ in range(4):
            send(window, 0x20a, 120 << 16, point)
        assert password_top() == before
        key(window, 0x22)
        key(window, 0x21)
        assert password_top() == before
    finally:
        resize(0)
    assert size(window) == (width, height)


def check_profile_keys(window):
    footer_before = footer(window, "mode-standard")
    scale = size(window)[0] / 840
    home_click(window, "performance")  # No transport controls on the shared screen.
    assert footer(window, "mode-shared") == footer_before
    home_click(window, "virtual_display")
    compatible = footer(window, "mode-compatible")
    assert compatible != footer_before
    home_click(window, "performance")  # Hidden controls must not accept a click.
    assert footer(window, "mode-compact") == compatible
    home_click(window, "customize")
    home_click(window, "virtual_display")
    home_click(window, "performance")
    performance = footer(window, "mode-performance")
    assert performance not in (compatible, footer_before)
    home_click(window, "virtual_display")
    assert footer(window, "mode-keep-performance") == performance
    home_click(window, "standard")
    assert footer(window, "mode-back") == footer_before
    home_click(window, "address")
    for _ in range(6):  # Username, password, reveal, name help, remember address, mode.
        key(window, 0x09)

    def selected(name):
        time.sleep(0.1)
        pixel = snapshot(window, name)
        # Sample the selected segment away from its text.
        def tint(i):
            b, _, r = pixel(round((560, 652, 751)[i] * scale), round(224 * scale))
            return b - r
        assert max(map(tint, range(3))) > 10
        return max(range(3), key=tint)

    key(window, 0x27)  # Virtual display starts with TCP.
    assert footer(window, "mode-tcp") == compatible
    key(window, 0x09)  # Collapse button
    key(window, 0x09)  # Move to transport.
    key(window, 0x27)
    assert footer(window, "mode-high") == performance
    key(window, 0x25)
    assert footer(window, "mode-return-tcp") == compatible
    key(window, 0x09)  # Picture presets have a separate tab stop.
    assert selected("profile") == 0
    key(window, 0x27)
    assert selected("profile-right") == 1
    key(window, 0x27)
    assert selected("profile-lan") == 2
    key(window, 0x25)
    key(window, 0x25)
    assert selected("profile-left") == 0
    home_click(window, "standard")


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
        if name is not None and len(sys.argv) > 2:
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
    compact = width / scale < 940
    two_rows = compact or control.startswith("tabbed_")
    control = control.removeprefix("tabbed_")
    top = 44 if two_rows else 0
    caption = 44 if width / scale >= 1180 else 40
    edge = (10 if compact else 14) if two_rows else caption * 3 + 12
    offsets = dict(disconnect=68, leave=16, sidebar=178 if compact else 202,
                   full=278 if compact else 332, transfer=368 if compact else 447)
    if control in offsets:
        return width - round((edge + offsets[control]) * scale), round((top + BAR_HEIGHT / 2) * scale)
    if control == "devices":
        return round(24 * scale), round(22 * scale)
    if control == "add":
        return round((296 if two_rows else 62) * scale), round(24 * scale)
    if control in ("details", "clipboard", "share_text"):
        x = (56 if control == "details" else 160) if two_rows else (110 if control == "details" else 225)
        if control == "clipboard":
            # The chevron opens settings independently from the text-only action.
            right = width / scale - edge - (416 if compact else 506)
            x = min(256 if two_rows else 320, right) - 14
        return round(x * scale), round((top + (27 if two_rows else 38)) * scale)
    raise KeyError(control)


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
    title = screen_point(window, round(120 * scale), round(16 * scale))
    assert send(window, 0x84, 0, title) == 2, "The host or application title must be draggable"
    assert hit(width - round(button * 0.5 * scale)) == 20  # HTCLOSE
    assert hit(width - round(button * (1.5 if home else 2.5) * scale)) == 8  # HTMINBUTTON
    if home:
        for control in ("devices", "guide", "settings", "help", "language"):
            assert hit(home_point(window, control)[0]) == 1, control
        return
    assert hit(width - round(button * 1.5 * scale)) == 9, "Expose the native maximize/snap target"
    for control in ("disconnect", "leave", "full", "clipboard", "share_text", "sidebar", "transfer", "details", "devices", "add"):
        point = screen_point(window, *toolbar_point(window, control))
        assert send(window, 0x84, 0, point) == 1, control
    if not user.IsZoomed(window):
        assert send(window, 0x84, 0, screen_point(window, width // 2, 1)) == 12  # HTTOP


def check_window_actions(window):
    scale = user.GetDpiForWindow(window) / 96
    width, height = size(window)
    target = screen_point(window, round(120 * scale), round(16 * scale))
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


# The order is from the rendered menu. Start at the closer or at Help so that an
# optional display selector never changes the position of the input or app commands.
SIDE_ROWS = {"view": 1, "sharing": 2, "zoom": 3, "quality": 4, "audio": 4, "resolution": 5, "displays": 6,
             "pointer": -7, "ime": -6, "shortcuts": -5, "text": -4, "remote": -3, "app": -2, "session_help": -1}


def side_row(window, name, *, invoke=True):
    tabbed = name.startswith("tabbed_")
    row = SIDE_ROWS[name.removeprefix("tabbed_")]
    mouse(window, *toolbar_point(window, "tabbed_sidebar" if tabbed else "sidebar"))
    key(window, 0x24 if row >= 0 else 0x23)  # Home / End
    for _ in range(row if row >= 0 else -row - 1):
        key(window, 0x28 if row >= 0 else 0x26)
    paint_controls(window)
    if invoke:
        assert user.PostMessageW(window, WM_KEYDOWN, 0x0d, 1)
        assert user.PostMessageW(window, WM_KEYUP, 0x0d, 1)


def check_disabled(window, name):
    side_row(window, name)
    time.sleep(0.10)
    wait_for_keyboard(window)
    assert user.IsWindowEnabled(window)
    key(window, 0x1b)


def post_button(window, control):
    if control == "device_key":
        user.PostMessageW(window, 0x100, 0x5d, 1)  # VK_APPS
        return
    context = control == "device_context"
    x, y = home_point(window, control) if context or control in (
        "tab_list", "device_more", "settings", "help", "language") else toolbar_point(window, control)
    point = (y << 16) | x
    user.PostMessageW(window, 0x204 if context else WM_LBUTTONDOWN, 2 if context else 1, point)
    user.PostMessageW(window, 0x205 if context else WM_LBUTTONUP, 0, point)


class GuiThreadInfo(c.Structure):
    _fields_ = [("cbSize", w.DWORD), ("flags", w.DWORD), ("active", w.HWND), ("focus", w.HWND),
                ("capture", w.HWND), ("menu_owner", w.HWND), ("move", w.HWND), ("caret", w.HWND),
                ("caret_rect", w.RECT)]


def wait_for_keyboard(window):
    # The viewer checks both GetActiveWindow and GetFocus. A modal can
    # return focus before the top-level window becomes active again.
    thread = user.GetWindowThreadProcessId(window, None)
    root = user.GetAncestor(window, 2)  # GA_ROOT, also for child edits
    assert root, "Missing keyboard target"

    def ready():
        info = GuiThreadInfo(cbSize=c.sizeof(GuiThreadInfo))
        assert user.GetGUIThreadInfo(thread, c.byref(info))
        return info.active == root and info.focus == window and not info.menu_owner and user.IsWindowEnabled(window)

    wait_for(ready)


def menu_items(window, control, checked=False, select=None, dark=None, branch=None, layout=False, already_open=False):
    if control == "transfer" and branch is None:
        branch = {63: 2, 67: 2, 65: 2, 68: 2, 66: 3, 62: 3, 61: 4, 60: 4}.get(select)
    # Only interact with the popup belonging to this test viewer.
    thread = user.GetWindowThreadProcessId(window, None)

    def popup(expected=None):
        # A visible menu window alone doesn't tell us which thread is accepting menu input.
        info = GuiThreadInfo(cbSize=c.sizeof(GuiThreadInfo))
        assert user.GetGUIThreadInfo(thread, c.byref(info))
        mode = 0x08 if control == "system" else 0x10  # GUI_SYSTEMMENUMODE / GUI_POPUPMENUMODE
        if info.menu_owner != window or not info.flags & mode:
            return None
        handle = None
        while True:
            handle = user.FindWindowExW(None, handle, "#32768", None)
            if not handle:
                return None
            if user.GetWindowThreadProcessId(handle, None) == thread and user.IsWindowVisible(handle):
                if expected is None or send(handle, 0x01e1, 0, 0) == expected:
                    return handle

    side = control.removeprefix('tabbed_') in SIDE_ROWS
    if not already_open:
        if side:
            side_row(window, control)
        else:
            post_button(window, control)
    root = menu_window = wait_for(popup)
    try:
        menu = send(root, 0x01e1, 0, 0)  # MN_GETHMENU
        if branch is not None:
            child = user.GetSubMenu(menu, branch)
            assert child, f"Missing submenu {branch} in {control}"
            send(root, 0x01ed, branch, 0)
            assert user.PostMessageW(root, 0x01ef, branch, 0)
            menu_window = wait_for(lambda: popup(child))
            menu = child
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
                if control in ("settings", "language"):
                    # The current choice must be visible at the trailing edge even without hover.
                    frame, row = w.RECT(), w.RECT()
                    assert user.GetWindowRect(menu_window, c.byref(frame))
                    index = next(i for i in range(count) if user.GetMenuState(menu, i, 0x400) & 8)
                    assert user.GetMenuItemRect(None, menu, index, c.byref(row))
                    unit = size(window)[0] / 840
                    right = row.right - frame.left
                    mid = (row.bottom + row.top) // 2 - frame.top
                    mark = [pixel(right - round(i * unit), mid + round(j * unit))
                            for i in range(12, 35) for j in range(-7, 8)]
                    assert max(b - r for b, _, r in mark) > 70, "Missing selected option checkmark"
        if layout:
            return [(None if user.GetSubMenu(menu, i) else user.GetMenuItemID(menu, i),
                     not (user.GetMenuState(menu, i, 0x400) & 3)) for i in range(count)]
        if select is not None:
            ids = [user.GetMenuItemID(menu, i) for i in range(count)]
            assert select in ids, (select, ids)
            assert user.GetMenuStringW(menu, select, label, len(label), 0)  # MF_BYCOMMAND

            # On inactive desktops the menu loop can ignore posted keys.
            # Click only this popup's row and check its highlight before release.
            index = ids.index(select)
            send(menu_window, 0x01ed, index, 0)  # MN_BUTTONDOWN
            flags = user.GetMenuState(menu, index, 0x400)
            assert flags != -1 and flags & 0x80 and not flags & 3, (select, flags)
            assert user.PostMessageW(menu_window, 0x01ef, index, 0)  # MN_BUTTONUP
            wait_for(lambda: not user.IsWindow(root))
            return label.value
        return {user.GetMenuItemID(menu, i) for i in range(count)
                if (not checked or user.GetMenuState(menu, i, 0x400) & 8)
                and (control != "transfer" or not user.GetMenuState(menu, i, 0x400) & 3)}
    finally:
        if user.IsWindow(root):
            user.PostMessageW(window, 0x1f, 0, 0)  # WM_CANCELMODE
            wait_for(lambda: not user.IsWindow(root))
        if side and select not in (82, 84, 87, 122, 511, 512, 513, 514, 515):
            wait_for_keyboard(window)
            key(window, 0x1b)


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


def confirm_retry_exit(window):
    for choice in (2, 1):
        user.PostMessageW(window, 0x10, 0, 0)
        dialog = owned_dialog(window, 402)
        text = value_of(user.GetDlgItem(dialog, 402))
        assert "重试" in text or "retries" in text, text
        assert send(dialog, 0x400, 0, 0) & 0xffff == 2
        user.PostMessageW(user.GetDlgItem(dialog, choice), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))
        if choice == 2:
            assert user.IsWindow(window)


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


def restore_sharing(window):
    dialog = open_settings(window)
    share = user.GetDlgItem(dialog, 211)
    assert user.IsWindowEnabled(share) and not send(share, 0xf0, 0, 0)
    send(share, 0xf5, 0, 0)
    send(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
    wait_for(lambda: not user.IsWindow(dialog))
    wait_for_keyboard(window)


def value_of(hwnd):
    text = c.create_unicode_buffer(send(hwnd, 0x0E, 0, 0) + 1)  # WM_GETTEXTLENGTH
    send(hwnd, 0x0D, len(text), c.addressof(text))
    return text.value


def compact_toolbar(window, normal, peer):
    bounds = w.RECT()
    assert user.GetWindowRect(window, c.byref(bounds))
    scale = user.GetDpiForWindow(window) / 96
    flags = 0x16  # SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE

    def secure(sample, center):
        cx, cy = center
        def green(rgb):
            b, g, r = rgb
            return g > 95 and g - r > 45 and g - b > 9
        return sum(green(sample(cx + x, cy + y)) for x in range(-round(38 * scale), round(38 * scale))
                   for y in range(-round(10 * scale), round(10 * scale))) > 30

    assert secure(normal, toolbar_point(window, "details"))
    # Keep the test desktop live across long menu sequences. Refresh the
    # unchanged top-left pixel so a link interruption cannot hide a tooltip.
    corner = update(rect(0, 0, 1, 1, 0, bytes.fromhex("ce643000")))
    for span, mode in ((680, "compact"), (960, "medium")):
        peer.sendall(corner)
        assert user.SetWindowPos(window, None, 0, 0, round(span * scale), round(460 * scale), flags)
        time.sleep(0.2)
        pixel = snapshot(window, "viewer-" + mode)
        check_frame(window)
        assert secure(pixel, toolbar_point(window, "details")), "Missing security status"
        menu_items(window, "app", select=502 if system_dark() else 503)
        switched = snapshot(window, "alternate-" + mode)
        assert switched(8, 8) != pixel(8, 8)
        assert secure(switched, toolbar_point(window, "details"))
        menu_items(window, "app", select=501)
        assert snapshot(window, "restored-" + mode)(8, 8) == pixel(8, 8)

        host_x = round(120 * scale)
        send(window, 0x2a0, 2, screen_point(window, host_x, round(16 * scale)))  # WM_NCMOUSEHOVER
        time.sleep(0.1)
        details = snapshot(window, "details-" + mode)
        bar = 98 if mode == "compact" else 54
        y = round((bar + 15) * scale)
        assert details(host_x, y) != pixel(host_x, y)
        send(window, 0x2a2, 0, 0)  # WM_NCMOUSELEAVE

        # Test the actual Local zoom menu, including the radio indicator after each change.
        peer.sendall(corner)
        assert 41 in menu_items(window, "zoom", checked=True)
        for choice, selected, name in ((42, {42}, "original"), (43, set(), "smaller"),
                                       (44, {42}, "bigger"), (41, {41}, "fit")):
            menu_items(window, "zoom", select=choice)
            peer.sendall(corner)
            assert menu_items(window, "zoom", checked=True) == selected, name
            snapshot(window, name + "-" + mode)

        peer.sendall(corner)
        side_row(window, "view")
        time.sleep(0.15)
        key(window, 0x1b)
        # Wait for the closing panel to uncover the desktop under the tooltip.
        x, y = toolbar_point(window, "full")
        sample_y = round((bar + 12) * scale)
        wait_for(lambda: snapshot(window, None)(x, sample_y) == pixel(x, sample_y))
        locked = snapshot(window, "readonly-" + mode)
        assert secure(locked, toolbar_point(window, "details")), "Test peer stopped updating"
        assert any(locked(x, y) != pixel(x, y) for x in range(round(88 * scale), round(275 * scale))
                   for y in range(round(6 * scale), round(26 * scale))), "View only must be visible"
        send(window, 0x2a1, 0, (y << 16) | x)  # WM_MOUSEHOVER
        time.sleep(0.1)
        tip = snapshot(window, "tooltip-" + mode)
        assert tip(x, sample_y) != locked(x, sample_y)
        send(window, 0x2a3, 0, 0)  # WM_MOUSELEAVE
        peer.sendall(corner)
        key(window, 0x79)
        dialog = open_settings(window)
        send(user.GetDlgItem(dialog, 2), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))
    assert user.SetWindowPos(window, None, 0, 0, bounds.right - bounds.left, bounds.bottom - bounds.top, flags)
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


def check_language(window):
    def title(name):
        time.sleep(0.12)
        pixel = snapshot(window, name)
        scale = size(window)[0] / 840
        return b"".join(pixel(round(x * scale), round(y * scale))
                        for x in range(34, 175) for y in range(92, 125))

    assert menu_items(window, "language", checked=True, dark=system_dark()) == {508}, "Start with the Windows language"
    assert menu_items(window, "language") - {0} == {508, 509, 510}
    original = title("language-first")
    switch_language(window)
    assert title("language-other") != original
    assert menu_items(window, "language", checked=True) in ({509}, {510})
    switch_language(window)
    assert menu_items(window, "language", checked=True) == {508}
    assert title("language-back") == original


def check_appearance(window, prefs):
    dark = system_dark()
    scale = size(window)[0] / 840
    name = "dark" if dark else "light"
    first = snapshot(window, "connect-" + name)
    assert (first(8, 8)[2] < 100) == dark, "Default theme should match Windows apps"
    assert menu_items(window, "settings") - {0} == {501, 502, 503, 507, 516, 517, 87}
    assert menu_items(window, "settings", checked=True, dark=dark) == {501, 516}
    theme = 502 if dark else 503
    menu_items(window, "settings", select=theme)
    time.sleep(0.15)
    other = snapshot(window, "connect-" + ("light" if dark else "dark"))
    for x, y in ((6, 6), (350, 189), (460, 106), (310, 535)):
        assert (other(round(x * scale), round(y * scale))[2] < 100) != dark
    assert menu_items(window, "settings", checked=True, dark=not dark) == {theme, 516}
    menu_items(window, "settings", select=501)
    assert menu_items(window, "settings", checked=True) == {501, 516}
    menu_items(window, "settings", select=516)
    assert menu_items(window, "settings", checked=True) == {501}
    saved_preferences(prefs, "HardwareDecode", False)
    menu_items(window, "settings", select=516)
    assert menu_items(window, "settings", checked=True) == {501, 516}
    lines = saved_preferences(prefs, "HardwareDecode", True)
    assert any(line.startswith("Theme=") for line in lines)
    assert not any(line.startswith("Motion=") for line in lines)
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
    check_language(window)
    normal = footer(window, "connect")
    assert {511, 512, 513} <= menu_items(window, "help")
    assert 87 in menu_items(window, "settings")
    prefs = Path(settings) / "CorgiDesk" / "preferences.ini"
    check_appearance(window, prefs)
    assert 507 not in menu_items(window, "settings", checked=True), "An unconfigured profile must start quiet"
    home_click(window, "chime")
    wait_for_chimes(prefs, True)
    home_click(window, "chime")
    wait_for_chimes(prefs, False)
    time.sleep(0.15)
    snapshot(window, "sound-muted")
    check_short_form(window)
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
    home_click(window, "virtual_display")
    home_click(window, "performance")
    home_click(window, "read_only")
    time.sleep(0.2)
    snapshot(window, "options-other")
    home_click(window, "standard")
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
        compact_toolbar(window, snapshot(window, "viewer"), peer)
        key(window, 0x79)  # View only prevents image transfers on an encrypted desktop.
        locked = menu_items(window, "transfer", layout=True)
        assert locked[:6] == [(69, False), (70, True), (None, False), (None, False),
                              (None, False), (71, True)], locked
        assert (0, False) in locked[6:], "Explain disabled transfers"
        menu_items(window, "transfer", select=70)
        wait_for_keyboard(window)
        time.sleep(0.12)
        restricted = snapshot(window, "empty-tasks")
        w, h = size(window)
        dpi = user.GetDpiForWindow(window) / 96
        y = h - round(60 * dpi)
        assert restricted(w // 2, y) != restricted(w // 2 + round(220 * dpi), y), "Keep notices compact"
        key(window, 0x79)
        restore_sharing(window)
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
    _, y = home_point(window, "help")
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
