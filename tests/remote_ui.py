"""The Mac, its keys and every disconnect decision stay on the selected desktop."""
from contextlib import closing
from pathlib import Path
import sys
import tempfile
import time

from apple_desktop import pushing
from apple_peer import FRAME, message
from loopback import listener, read, secure_desktop
from shortcuts_ui import active_desktop
from ui_smoke import (check_dialog, check_disabled, fill, find_viewer, home_click, key, menu_items, owned_dialog, post_button,
                      quiet_environment, send, size, snapshot, user, value_of, wait_for, wait_for_desktop)
from ui_viewer import launch_viewer


def exercise(proc, server):
    window = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(window, 101))
    target = "127.0.0.1:" + str(server.getsockname()[1])
    fill(user.GetDlgItem(window, 101), target)
    fill(user.GetDlgItem(window, 102), "desktop")

    def connect():
        fill(user.GetDlgItem(window, 103), "test")
        send(window, 0x111, 1, 0)

    def confirm(yes, name=None, request_color=None):
        dialog = owned_dialog(window, 402)
        check_dialog(window, dialog)
        text = value_of(user.GetDlgItem(dialog, 402))
        assert target in text and "desktop" in text and "test" not in text, text
        if name == "restart-menu":
            assert "VPN" in text and ("备用连接" in text or "another way to connect" in text), text
        assert send(dialog, 0x400, 0, 0) & 0xffff == 2  # DM_GETDEFID
        if name == "lock-unverified":
            wait_for(lambda: user.IsWindowEnabled(user.GetDlgItem(dialog, 1)))
            heading = value_of(user.GetDlgItem(dialog, 401))
            assert "快捷键已发出" in heading or "Shortcut sent" in heading, heading
            assert "未确认" in heading or "unconfirmed" in heading, heading
            assert "密码" in text or "password" in text, text
            assert value_of(user.GetDlgItem(dialog, 2)) in ("返回查看", "Go back to check")
        if name:
            pixel = snapshot(dialog, name)
            width, height = size(dialog)
            # Compare button fills in the current theme, away from labels and focus borders.
            left = pixel(width // 10, height * 37 // 40)
            right = pixel(width * 9 // 10, height * 37 // 40)
            if name == "lock-unverified":
                assert left == request_color and right != request_color, (left, right, request_color)
        button = user.GetDlgItem(dialog, 1 if yes else 2)
        wait_for(lambda: user.IsWindowEnabled(button))
        if name == "lock-unverified":
            assert user.PostMessageW(button, 0x100, 0x0d, 1)  # Enter keeps the desktop open.
        else:
            user.PostMessageW(button, 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))
        if name == "lock-screen":
            return right

    def chord(*symbols):
        for down, keys in ((1, symbols), (0, reversed(symbols))):
            for symbol in keys:
                event = message(peer)
                assert event == ("key", down, symbol), (event, down, symbol)

    connect()
    with active_desktop(server) as (peer, _):
        wait_for_desktop(window)
        time.sleep(0.15)
        assert menu_items(window, "remote") - {0} == {82, 84, 91, 92, 93}
        menu_items(window, "remote", select=91)
        for symbol in (0xffe1, 0xffe2, 0xffe3, 0xffe4, 0xffe7, 0xffe8, 0xffe9, 0xffea, 0xffeb, 0xffec):
            assert message(peer) == ("key", 0, symbol)
        menu_items(window, "remote", select=92)
        chord(0xffe4, 0xff51)
        menu_items(window, "remote", select=93)
        chord(0xffe4, 0xff53)
        assert menu_items(window, "leave") == {1, 2, 3}
        menu_items(window, "remote", select=82)
        confirm(False)
        menu_items(window, "remote", select=82)
        dialog = owned_dialog(window, 402)
        send(dialog, 6, 0, 0)  # WM_ACTIVATE, WA_INACTIVE
        wait_for(lambda: not user.IsWindow(dialog))
        menu_items(window, "remote", select=84)
        confirm(True, "restart-menu")
        chord(0xffe4, 0xffbf)
        focus_record = peer.rx
        chord(0xff54)  # Never select a menu item or send Return.
        assert peer.rx > focus_record, "A real Mac needs time to focus the menu before Down"
        # A pending Down must never follow the user into another app or past
        # an explicit cancellation. Use a later key as a barrier on the wire.
        for cancel in ("escape", "focus", "view only"):
            menu_items(window, "remote", select=84)
            confirm(True)
            chord(0xffe4, 0xffbf)
            if cancel == "escape":
                key(window, 0x1b)
                chord(0xff1b)
            elif cancel == "focus":
                send(window, 8, 0, 0)  # WM_KILLFOCUS
            else:
                key(window, 0x79)
                key(window, 0x79)
            time.sleep(0.3)
            # An arrow gives a fixed keysym regardless of Caps Lock or keyboard layout.
            key(window, 0x27)
            chord(0xff53)
        menu_items(window, "remote", select=82)
        request_color = confirm(True, "lock-screen")
        chord(0xffe4, 0xffeb, ord("q"))
        menu_items(window, "leave", select=3)
        assert 3 in menu_items(window, "leave", checked=True)
        key(window, 0x79)
        check_disabled(window, "remote")
        key(window, 0x79)
        assert 3 not in menu_items(window, "leave", checked=True)
        menu_items(window, "leave", select=2)
        confirm(True)
        chord(0xffe4, 0xffeb, ord("q"))
        confirm(False, "lock-unverified", request_color)
        key(window, 0x25)
        chord(0xff51)
        menu_items(window, "leave", select=3)
        post_button(window, "disconnect")
        confirm(True)
        chord(0xffe4, 0xffeb, ord("q"))
        confirm(True)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 103)))

    connect()
    with active_desktop(server) as (peer, push):
        wait_for_desktop(window)
        time.sleep(0.15)
        assert 3 not in menu_items(window, "leave", checked=True)
        menu_items(window, "remote", select=82)
        dialog = owned_dialog(window, 402)
        push(bytes.fromhex("1400000400010001"))
        wait_for(lambda: not user.IsWindow(dialog))
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 103)))
    # Only a new control session inherits the opt-in. Cancel keeps the desktop open.
    menu_items(window, "settings", select=517)
    connect()
    with active_desktop(server) as (peer, _):
        wait_for_desktop(window)
        assert 3 in menu_items(window, "leave", checked=True)
        post_button(window, "disconnect")
        confirm(False)
        key(window, 0x25)
        chord(0xff51)
        menu_items(window, "leave", select=1)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 103)))
    home_click(window, "read_only")
    connect()
    with closing(server.accept()[0]) as sock:
        sock.settimeout(6)
        peer = secure_desktop(sock, "mac", 16, 16, commands={9, 31, 33, 34}, clipboard=True)
        peer.send_record(FRAME)
        assert read(peer, 16) == pushing(16, 16)
        wait_for_desktop(window)
        post_button(window, "disconnect")
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 103)))
        assert not peer.recv(1), "View only must disconnect without sending a lock shortcut"
    send(window, 0x10, 0, 0)
    assert proc.wait(timeout=5) == 0


if __name__ == "__main__":
    with closing(listener()) as server, tempfile.TemporaryDirectory() as folder:
        proc = launch_viewer(Path(sys.argv[1]), quiet_environment(folder), activate=True)
        try:
            exercise(proc, server)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
