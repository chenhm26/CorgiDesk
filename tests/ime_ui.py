"""Simulate Unicode IME result messages, never a system keyboard or real clipboard."""
from contextlib import closing
from pathlib import Path
from struct import pack, unpack
import sys
import tempfile
import time

from apple_desktop import pushing
from apple_peer import FRAME, archive, message, reply, request
from loopback import listener, read, secure_desktop
from ui_smoke import (WM_KEYDOWN, WM_KEYUP, side_row, check_disabled, fill, find_viewer, key, menu_items, owned_dialog, quiet_environment,
                      restore_sharing, screen_point, send, user, wait_for, wait_for_desktop)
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

    def packet(size):
        first = read(peer, 1)
        if first == b"\x03":
            # A long composition can outlast the five-second idle check.
            probe = first + read(peer, 9)
            assert probe == pack(">BB4H", 3, 0, 0, 0, 1, 1), probe.hex()
            peer.send_record(FRAME)
            first = read(peer, 1)
        return first + read(peer, size - 1)

    def expect_key(symbol):
        expected = b"".join(pack(">BBxxI", 4, down, symbol) for down in (1, 0))
        actual = packet(8) + packet(8)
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
        assert packet(4) + packet(4) == bytes.fromhex("0a0000000a000001")
        compose()
        processed_key(0x79, repeat=True)  # Pinyin already consumed F10.
        assert packet(4) == bytes.fromhex("0a000000")
        commit("禁止")
        key(window, 0x79)
        assert packet(4) == bytes.fromhex("0a000001")
        # Microsoft Pinyin leaves only WM_SYSKEYUP during composition.
        compose()
        send(window, 0x105, 0x79, 0xc0440001)
        commit("禁止")
        send(window, 0x105, 0x79, 0xc0440001)  # Cannot turn control back on.
        key(window, 0x79)
        assert packet(4) + packet(4) == bytes.fromhex("0a0000000a000001")
        compose()
        commit("\ud83d")
        compose()
        commit("\ude42\r\n")
        # Check what reaches the peer. Insertion in a Mac document is a separate test.
        for sample in ("十二月报表 2026，Hello!🙂", "中文骑行", "🙂", "甲🙂乙", "甲𠮷乙", "甲中乙"):
            compose()
            commit(sample)
            key(window, 0x25)
            for char in sample:
                code = ord(char)
                expect_key(code if code <= 255 else 0x01000000 | code)
            expect_key(0xff51)  # no missing, extra or split keys before Left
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
        assert packet(4) == bytes.fromhex("0a000000")
        commit("禁止")
        key(window, 0x71)
        assert packet(4) == bytes.fromhex("0a000001")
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
        # Sharing alone must never send an IME commit to the clipboard.
        assert (10, False) in menu_items(window, "ime", layout=True)
        restore_sharing(window)
        menu_items(window, "ime", select=8)
        compose()
        commit("🙂")
        expect_key(0x0101f642)
        menu_items(window, "ime", select=10)
        assert 10 in menu_items(window, "ime", checked=True)

        def start_text(sample):
            compose()
            commit(sample)
            assert message(peer) == ("send", archive(sample))
            token = request(peer)
            assert user.RemovePropW(window, "CorgiDeskTestFocusChecked")
            return token

        def paste():
            for down, symbol in ((1, 0xffeb), (1, ord("v")), (0, ord("v")), (0, 0xffeb)):
                assert message(peer) == ("key", down, symbol)

        # Plain text stays on the key path. A whole mixed commit must paste
        # once before the next result and navigation key, with no extra Return.
        compose()
        commit("中")
        expect_key(0x01004e2d)
        sample = "骑行🙂计划，甲𠮷乙"
        token = start_text(sample)
        compose()
        commit("好")
        key(window, 0x25)
        peer.send_record(reply(token, sample))
        paste()
        expect_key(0x0100597d)
        expect_key(0xff51)

        # Consecutive mixed results need independent read-back tokens.
        # Ignore IME control units rather than pasting them into a terminal.
        token = start_text("甲🙂")
        compose()
        commit("𠮷乙\r\n")
        peer.send_record(reply(token, "甲🙂"))
        paste()
        assert message(peer) == ("send", archive("𠮷乙"))
        second = request(peer)
        assert second != token
        peer.send_record(reply(second, "𠮷乙"))
        paste()
        compose()
        commit("\ud83d")
        compose()
        commit("\ude42")
        key(window, 0x25)
        expect_key(0xff51)

        for reason in ("missing", "inactive"):
            token = start_text(sample)
            compose()
            commit("禁止")
            if reason == "inactive":
                assert user.SetPropW(window, "CorgiDeskTestInactive", 1)
            peer.send_record(reply(token, sample.replace("𠮷", "") if reason == "missing" else sample))
            wait_for(lambda: user.GetPropW(window, "CorgiDeskTestFocusChecked"))
            if reason == "inactive":
                assert user.RemovePropW(window, "CorgiDeskTestInactive")
            key(window, 0x25)
            expect_key(0xff51)
        # Killing focus, even briefly, cancels the paste and queued input.
        token = start_text("失焦🙂")
        key(window, 0x25)
        send(window, 8, 0, 0)
        key(window, 0x27)
        expect_key(0xff53)
        # A late acknowledgement cannot paste into the refocused document.
        second = start_text("新的🙂")
        assert second != token
        peer.send_record(reply(token, "失焦🙂") + reply(second, "新的🙂"))
        paste()
        # A selector or joiner alone can require pasting even with no surrogate.
        for text in ("甲❤️乙", "甲\u200d乙", "家庭👩‍👩‍👧‍👦", "👋🏻！", "我的🇨🇳与𠀋"):
            token = start_text(text)
            compose()
            commit("后")
            peer.send_record(reply(token, text))
            paste()
            expect_key(0x01000000 | ord("后"))

        # Escape and queue overflow must discard pending text and late replies.
        for pending in (1, 129):
            token = start_text("取消🙂")
            for _ in range(pending):
                compose()
                commit("等")
            if pending == 1:
                key(window, 0x1b)
                expect_key(0xff1b)
            second = start_text("重试🙂")
            assert second != token
            peer.send_record(reply(token, "取消🙂") + reply(second, "重试🙂"))
            paste()
            key(window, 0x27)
            expect_key(0xff53)

        # Check the UTF-8 limit after conversion. Never send a partial prefix.
        compose()
        commit("你" * 21845 + "🙂")
        key(window, 0x25)
        expect_key(0xff51)

        # Sharing is revoked by view-only. Re-enabling control and sharing
        # must not restore clipboard input without a fresh selection.
        key(window, 0x71)
        assert packet(4) == bytes.fromhex("0a000000")
        key(window, 0x71)
        assert packet(4) == bytes.fromhex("0a000001")
        restore_sharing(window)
        assert 8 in menu_items(window, "ime", checked=True)
        compose()
        commit("𠮷")
        expect_key(0x01020bb7)
        assert not user.GetPropW(window, "CorgiDeskTestCopied")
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
