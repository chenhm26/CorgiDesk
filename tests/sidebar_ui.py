"""Use an encrypted synthetic desktop to verify local panel and pointer boundaries."""
from contextlib import closing
import ctypes as c
from ctypes import wintypes as w
import sys
import tempfile
import time

from access_ui import accessible
from loopback import events, listener, secure_desktop
from ui_smoke import (desktop, fill, find_viewer, key, menu_items, mouse, owned_dialog, paint_controls, quiet_environment,
                      screen_point, send, size, snapshot, toolbar_point, user, wait_for,
                      wait_for_desktop, wait_for_keyboard)
from ui_viewer import launch_viewer


def keyboard_toolbar(win):
    user.GetSystemMenu.argtypes = (w.HWND, w.BOOL)
    user.GetSystemMenu.restype = w.HMENU
    menu = user.GetSystemMenu(win, False)
    label = c.create_unicode_buffer(80)
    assert menu and user.GetMenuStringW(menu, 0x2100, label, len(label), 0)
    assert "&T" in label.value
    send(win, 0x104, 0x12, 1)  # Physical Alt down before Alt+Space.
    assert user.PostMessageW(win, 0x104, 0x20, 0x20000001)
    menu_items(win, "system", select=0x2100, already_open=True)
    wait_for(lambda: accessible(win)[1] == 0x2b)  # ROLE_SYSTEM_PUSHBUTTON
    send(win, 0x105, 0x12, 1)
    key(win, 0x24)  # Home, connection details
    for _ in range(5):
        key(win, 0x27)  # Right to Session settings
    key(win, 0x0d)
    key(win, 0x28)
    paint_controls(win)
    name, role, state = accessible(win)
    assert ("View only" in name or "只读" in name) and role == 0x2c and not state & 16, (name, role, state)
    key(win, 0x20)  # View only on
    paint_controls(win)
    assert accessible(win)[2] & 16  # STATE_SYSTEM_CHECKED
    key(win, 0x1b)  # Back to the toolbar
    key(win, 0x24)
    key(win, 0x27)  # Sharing
    assert user.PostMessageW(win, 0x100, 0x0d, 1)
    panel = owned_dialog(win, 211)
    assert not user.IsWindowEnabled(user.GetDlgItem(panel, 211))
    send(user.GetDlgItem(panel, 2), 0xf5, 0, 0)
    wait_for_keyboard(win)
    key(win, 0x79)  # F10 stays local
    key(win, 0x1b)  # Return to the remote desktop
    paint_controls(win)
    assert accessible(win)[1] == 10  # Restore the Windows client role

    key(win, 0x7a)  # F11
    paint_controls(win)
    width, _ = size(win)
    dpi = user.GetDpiForWindow(win) / 96
    sample = (width - round(21 * dpi), round(20 * dpi))
    normal = snapshot(win, None)(*sample)
    key(win, 0x79)
    paint_controls(win)
    assert snapshot(win, "full-readonly")(*sample) != normal, "View only must remain visible with the toolbar hidden"
    send(win, 0x104, 0x20, 0x20000001)
    paint_controls(win)
    assert accessible(win)[1] == 0x2b
    key(win, 0x1b)
    key(win, 0x79)
    key(win, 0x7a)
    paint_controls(win)


def exercise(proc, server):
    win = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(win, 103))
    name, role, state = accessible(user.GetDlgItem(win, 103))
    assert "Mac" in name and role == 0x2a and state & 0x20000000  # Protected text field
    for i, value in enumerate([f"127.0.0.1:{server.getsockname()[1]}", "desktop", "test-secret"]):
        fill(user.GetDlgItem(win, 101 + i), value)
    send(win, 0x111, 1, 0)
    with closing(server.accept()[0]) as sock:
        peer = secure_desktop(sock, "mac", 3840, 2160, commands={31, 33}, clipboard=True,
                              username=b"desktop", password=b"test-secret")
        peer.sendall(desktop())
        wait_for_desktop(win)
        wait_for_keyboard(win)
        received = events(peer)
        keyboard_toolbar(win)
        width, height = size(win)
        send(win, 0x100, 0x11, 1)  # Ctrl+wheel zoom stays local, including Ctrl itself.
        send(win, 0x20a, (120 << 16) | 8, screen_point(win, width // 2, height // 2))
        send(win, 0x101, 0x11, 1)
        key(win, 0x77)  # Restore fit
        dpi = user.GetDpiForWindow(win) / 96
        for span in (1280, 940, 720, 680):
            # Specify the client width even if the Windows sizing frame varies with DPI.
            rect_width = round(span * dpi)
            for _ in range(2):
                assert user.SetWindowPos(win, None, 0, 0, rect_width, round(760 * dpi), 0x16)
                rect_width += round(span * dpi) - size(win)[0]
            time.sleep(0.12)
            width, height = size(win)
            dock = width >= round(940 * dpi)
            header = round((54 if dock else 98) * dpi)
            panel = round(max(300, min(width / dpi * 0.28, 380)) * dpi)
            visible = width - panel
            viewport = visible if dock else width
            cy = (height + header) // 2
            before = snapshot(win, f"sidebar-{span}-closed")
            point = toolbar_point(win, "sidebar")
            assert send(win, 0x84, 0, screen_point(win, *point)) == 1, "Session settings must be reachable"
            mouse(win, *point)
            paint_controls(win)
            # The desktop changes size only once, even while the settings panel slides in.
            opening = snapshot(win, None)
            assert opening(viewport // 2 - 4, cy - 5) == bytes.fromhex("ce6430")
            assert opening(viewport // 2 + 4, cy - 5) == bytes.fromhex("889916")
            # Compare the background between the scrollbar (4–8 DIPs from the
            # edge) and the content (20 DIPs), at any monitor scale.
            sample_x = width - round(12 * dpi)
            def panel_in_place():
                frame = snapshot(win, None)
                return frame(visible + 4, cy - 5) == frame(sample_x, cy - 5) != before(sample_x, cy - 5)
            wait_for(panel_in_place)
            after = snapshot(win, f"sidebar-{span}")
            assert after(sample_x, cy) != before(sample_x, cy), "Missing session panel"
            y = cy - 5
            right, left = min(visible - 10, viewport // 2 + 4), viewport // 2 - 4
            assert after(left, y) == bytes.fromhex("ce6430"), "Fit shifted outside the desktop"
            assert after(right, y) == bytes.fromhex("889916"), "Fit must recenter in docked mode only"
            # Blank space in the panel must absorb mouse, scroll, text and IME actions.
            x = width - round(3 * dpi)
            mouse(win, x, y)
            send(win, 0x204, 2, y << 16 | x)
            send(win, 0x205, 0, y << 16 | x)
            send(win, 0x20a, -120 << 16, screen_point(win, x, cy))
            key(win, 0x23)  # End
            key(win, 0x26)
            key(win, ord("A"))
            send(win, 0x286, ord("中"), 1)
            paint_controls(win)
            snapshot(win, f"sidebar-{span}-scrolled")
            # A click inside the visible desktop must restore local focus to the Mac.
            mouse(win, viewport // 2, cy)
            first = next(e for e in received if e[0] == "key" or e[0] == "pointer" and e[1])
            assert first[:2] == ("pointer", 1) and abs(first[2] - 1920) < 7 and abs(first[3] - 1080) < 7, first
            mouse(win, *point)
            paint_controls(win)
            # If motion is enabled, the painted part of the closing panel still owns input.
            if snapshot(win, None)(width - 3, cy) != before(width - 3, cy):
                mouse(win, width - 3, cy)
                send(win, 0x20a, -120 << 16, screen_point(win, width - 3, cy))
            wait_for(lambda: snapshot(win, None)(sample_x, cy) == before(sample_x, cy))
            closed = snapshot(win, None)
            assert closed(sample_x, cy) == before(sample_x, cy)
            mouse(win, *point)
            key(win, 0x1b)
            paint_controls(win)
            wait_for(lambda: snapshot(win, None)(sample_x, cy) == before(sample_x, cy))
            assert snapshot(win, None)(sample_x, cy) == before(sample_x, cy), "Escape must restore the viewport"
            key(win, 0x25)
            sent = [next(e for e in received if e[0] == "key" or e[0] == "pointer" and e[1]) for _ in range(2)]
            assert sent == [("key", 1, 0xff51), ("key", 0, 0xff51)], sent
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 101)))


if __name__ == "__main__":
    with closing(listener()) as server, tempfile.TemporaryDirectory() as temp:
        process = launch_viewer(sys.argv[1], quiet_environment(temp), activate=True)
        try:
            exercise(process, server)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
    print("Docked and floating session settings, local-only input, viewport and Escape passed")
