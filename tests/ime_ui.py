"""Simulate Unicode IME result messages, never a system keyboard or real clipboard."""
from contextlib import closing
from pathlib import Path
from struct import pack, unpack
import sys
import tempfile
import time

from apple_desktop import pushing
from apple_peer import FRAME
from loopback import listener, read, secure_desktop
from ui_smoke import (WM_KEYDOWN, WM_KEYUP, side_row, check_disabled, fill, find_viewer, key, menu_items, owned_dialog, quiet_environment,
                      screen_point, send, user, wait_for, wait_for_desktop)
from ui_viewer import launch_viewer


def exercise(proc, server):
    window = wait_for(lambda: find_viewer(proc.pid))
    field = lambda i: user.GetDlgItem(window, i)
    wait_for(lambda: field(101))
    time.sleep(0.12)
    fill(field(101), "127.0.0.1:" + str(server.getsockname()[1]))
    fill(field(102), "desktop")
    fill(field(103), "test")
    send(window, 0x111, 1, 0)

    def compose():
        send(window, 0x10d, 0, 0)  # WM_IME_STARTCOMPOSITION

    def commit(value):
        units = value.encode("utf-16le", errors="surrogatepass")
        for char in unpack("<" + "H" * (len(units) // 2), units):
            send(window, 0x286, char, 1)  # WM_IME_CHAR
        send(window, 0x10e, 0, 0)  # WM_IME_ENDCOMPOSITION

    def processed_key(vk, repeat=False):
        # Exercise the message loop before TranslateMessage. No keyboard injection.
        flags = (user.MapVirtualKeyW(vk, 0) << 16) | 1
        assert user.PostMessageW(window, WM_KEYDOWN, 0xe5, flags)  # VK_PROCESSKEY
        if repeat:
            assert user.PostMessageW(window, WM_KEYDOWN, 0xe5, flags | (1 << 30))
        assert user.PostMessageW(window, WM_KEYUP, vk, flags | (3 << 30))

    def expect_key(symbol):
        expected = b"".join(pack(">BBxxI", 4, down, symbol) for down in (1, 0))
        actual = read(peer, 16)
        assert expected == actual, (expected.hex(), actual.hex())

    with closing(server.accept()[0]) as sock:
        peer = secure_desktop(sock, "mac", 16, 16, commands={9, 10, 31, 33, 34}, clipboard=True)
        peer.send_record(FRAME)
        assert read(peer, 16) == pushing(16, 16)
        wait_for_desktop(window)
        time.sleep(0.15)
        compose()
        commit("默认不用")
        label = menu_items(window, "ime", select=8)
        assert label in ("Windows 输入法", "Windows IME"), label
        compose()
        for choice in (0x20, 0x31, 0x0d):
            key(window, choice)
        commit("")  # Candidate canceled
        # After using the toolbar, the pointer can stay there while the user
        # starts typing. Showing the IME can repeat both notifications.
        parked = (16 << 16) | 86
        send(window, 0x200, 0, parked)
        send(window, 0x2a3, 0, 0)  # WM_MOUSELEAVE can precede a same-position hit test.
        compose()
        send(window, 0x84, 0, screen_point(window, 86, 16))
        send(window, 0x200, 0, parked)
        commit("你")
        key(window, 0x25)
        expect_key(0x01000000 | ord("你"))
        expect_key(0xff51)
        compose()
        send(window, 0x207, 0x10, parked)  # actual middle click at the same spot
        send(window, 0x208, 0, parked)
        commit("n")
        compose()
        send(window, 0x200, 0, (16 << 16) | 70)  # moving to local controls before the click
        commit("n")  # IME may send this before WM_LBUTTONDOWN
        compose()
        send(window, 0x84, 0, screen_point(window, 90, 16))  # direct hit, no preceding mouse move
        commit("n")
        compose()
        send(window, 8, 0, 0)  # WM_KILLFOCUS
        commit("过期")
        compose()
        key(window, 0x79)  # View only cancels pending input
        commit("禁止")
        check_disabled(window, "ime")
        key(window, 0x79)
        assert read(peer, 8) == bytes.fromhex("0a0000000a000001")
        compose()
        processed_key(0x79, repeat=True)  # Pinyin already consumed F10.
        assert read(peer, 4) == bytes.fromhex("0a000000")
        commit("禁止")
        key(window, 0x79)
        assert read(peer, 4) == bytes.fromhex("0a000001")
        # Microsoft Pinyin leaves only WM_SYSKEYUP during composition.
        compose()
        send(window, 0x105, 0x79, 0xc0440001)
        commit("禁止")
        send(window, 0x105, 0x79, 0xc0440001)  # Cannot turn control back on.
        key(window, 0x79)
        assert read(peer, 8) == bytes.fromhex("0a0000000a000001")
        compose()
        commit("\ud83d")
        compose()
        commit("\ude42\r\n")
        sample = "十二月报表 2026，Hello!🙂"
        compose()
        commit(sample)
        key(window, 0x25)
        for code in [ord(char) for char in sample] + [0xff51]:
            symbol = code if code <= 255 or code == 0xff51 else 0x01000000 | code
            expect_key(symbol)
        side_row(window, "shortcuts")
        dialog = owned_dialog(window, 1010)
        send(user.GetDlgItem(dialog, 1051), 0xf5, 0, 0)
        box = user.GetDlgItem(dialog, 1012)
        send(box, 0xf5, 0, 0)
        key(box, 0x71)  # F2 replaces F10 even when the IME swallows key down.
        send(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
        compose()
        key(window, 0x79)
        commit("好")
        expect_key(0x01000000 | ord("好"))
        compose()
        processed_key(0x71, repeat=True)
        assert read(peer, 4) == bytes.fromhex("0a000000")
        commit("禁止")
        key(window, 0x71)
        assert read(peer, 4) == bytes.fromhex("0a000001")
        assert 8 in menu_items(window, "ime", checked=True)
        assert menu_items(window, "ime", select=9) in ("Mac 输入法", "Mac input method")
        assert 8 not in menu_items(window, "ime", checked=True)
        processed_key(ord("A"))
        processed_key(ord("7"))
        expect_key(ord("a"))
        expect_key(ord("7"))
        assert not user.GetPropW(window, "CorgiDeskTestCopied")
        assert not user.GetPropW(window, "CorgiDeskTestFocusChecked")
        assert not (user.GetWindowLongW(window, -20) & 0x10)
    wait_for(lambda: user.IsWindowVisible(field(101)))
    send(window, 0x10, 0, 0)
    assert proc.wait(timeout=5) == 0


if __name__ == "__main__":
    if Path(sys.argv[1]).name.lower() != "clipboard_fixture.exe":
        raise RuntimeError("This test requires the memory clipboard fixture")
    with closing(listener()) as server, tempfile.TemporaryDirectory() as folder:
        proc = launch_viewer(sys.argv[1], quiet_environment(folder), activate=True)
        try:
            exercise(proc, server)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
