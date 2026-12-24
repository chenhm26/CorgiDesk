"""Check per-axis wheel settings on encrypted legacy and Apple Event2 connections."""
from contextlib import closing
from struct import unpack, unpack_from
import sys
import tempfile

from loopback import listener, read, secure_desktop
from ui_smoke import (desktop, fill, find_viewer, key, menu_items, owned_dialog, quiet_environment,
                      screen_point, send, size, snapshot, user, wait_for, wait_for_desktop, wait_for_keyboard)
from ui_viewer import launch_viewer


def incoming(peer):
    while True:
        kind = read(peer, 1)[0]
        if kind == 3:
            read(peer, 9)
        elif kind == 5:
            button, _, _ = unpack(">BHH", read(peer, 5))
            if button:
                return button
        elif kind == 23:
            assert read(peer, 3) == b"\0\0\x36"
            data = read(peer, 54)
            assert data[:4] == b"\0\1\0\x0b"
            return unpack_from(">ii", data, 22)
        elif kind == 4:
            return unpack(">BxxI", read(peer, 7))
        else:
            raise AssertionError(kind)


def exercise(process, server, precise):
    win = wait_for(lambda: find_viewer(process.pid))
    wait_for(lambda: user.GetDlgItem(win, 103))
    for i, value in enumerate([f"127.0.0.1:{server.getsockname()[1]}", "desktop", "test-secret"]):
        fill(user.GetDlgItem(win, 101 + i), value)
    send(win, 0x111, 1, 0)
    with closing(server.accept()[0]) as sock:
        commands = {23, 31, 33} if precise else {31, 33}
        peer = secure_desktop(sock, "mac", 3840, 2160, commands=commands, clipboard=True,
                              username=b"desktop", password=b"test-secret")
        peer.sendall(desktop())
        wait_for_desktop(win)
        wait_for_keyboard(win)
        width, height = size(win)
        point = screen_point(win, width // 2, height // 2)

        def roll(delta, horizontal=False):
            send(win, 0x20e if horizontal else 0x20a, delta << 16, point)

        def settings(command=None):
            return menu_items(win, "pointer", checked=True, branch=0, select=command)

        if not precise:
            assert settings() == {101}
            assert menu_items(win, "pointer", checked=True) == {120}
            roll(120)
            assert incoming(peer) == 8
            settings(100)
            roll(120)
            roll(-120, True)
            roll(120)
            roll(-120, True)
            assert [incoming(peer), incoming(peer)] == [8, 32]
            settings(103)
            settings(105)
            assert settings() == {103, 105}
            roll(120)
            assert [incoming(peer), incoming(peer)] == [16, 16]
            menu_items(win, "pointer", select=120)
        else:
            # A fresh process on the same profile must recover speed, sign and cursor size.
            assert settings() == {103, 105}
            assert not menu_items(win, "pointer", checked=True)
            roll(120)
            roll(120, True)
            assert [incoming(peer), incoming(peer)] == [(0, -80), (80, 0)]
            menu_items(win, "pointer", select=122)
            d = owned_dialog(win, 402)
            field = user.GetDlgItem(d, 402)
            line = wait_for(lambda: send(field, 0xce, 0, 0))  # EM_GETFIRSTVISIBLELINE
            send(field, 0x20a, 120 << 16, 0)
            assert send(field, 0xce, 0, 0) == line + 4
            snapshot(d, "scroll-preview")
            send(user.GetDlgItem(d, 1), 0xf5, 0, 0)
            wait_for_keyboard(win)
            key(win, 0x1b)
            menu_items(win, "pointer", select=121)
            assert settings() == {101}
            assert menu_items(win, "pointer", checked=True) == {120}
            roll(1)
            roll(2)
            assert incoming(peer) == (0, 1)
            key(win, 0x79)  # View only
            roll(120)
            key(win, 0x79)
        key(win, 0x25)
        assert [incoming(peer), incoming(peer)] == [(1, 0xff51), (0, 0xff51)]


if __name__ == "__main__":
    with closing(listener()) as server, tempfile.TemporaryDirectory() as temp:
        for precise in (False, True):
            proc = launch_viewer(sys.argv[1], quiet_environment(temp), activate=True)
            try:
                exercise(proc, server, precise)
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()
    print("Wheel speed, direction, persistence, cursor preference and read-only mode passed")
