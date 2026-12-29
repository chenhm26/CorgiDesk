"""Check shortcut chords and explicit text delivery over an encrypted loopback."""
from concurrent.futures import ThreadPoolExecutor
from contextlib import closing, contextmanager
from pathlib import Path
import sys
import tempfile
from threading import Event, Lock
import time

from apple_peer import COMMANDS, FRAME, archive, message, reply, request
from history_ui import accept_login
from loopback import listener, secure_desktop
from tabs_ui import visible
from ui_smoke import (WM_KEYDOWN, WM_KEYUP, desktop, fill, find_viewer, key, side_row, check_disabled, open_settings, owned_dialog,
                      quiet_environment, screen_point, send, size, snapshot, user, value_of, wait_for, wait_for_desktop)
from ui_viewer import launch_viewer


@contextmanager
def active_desktop(server):
    with closing(accept_login(server)) as sock, ThreadPoolExecutor(max_workers=1) as worker:
        sock.settimeout(5)
        peer = secure_desktop(sock, "mac", 3840, 2160, commands=COMMANDS, clipboard=True)
        peer.sendall(desktop())
        stopped = Event()
        writing = Lock()

        # Menu interaction can outlast the link watch. Frames and clipboard
        # replies share the same encrypted record sequence and must not interleave.
        def send_update(data):
            with writing:
                peer.send_record(data)

        def frames():
            while not stopped.wait(1):
                send_update(FRAME)

        updates = worker.submit(frames)
        try:
            yield peer, send_update
        finally:
            stopped.set()
            updates.result()


def exercise(proc, server, scenario=None):
    window = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(window, 101))
    time.sleep(0.12)
    fill(user.GetDlgItem(window, 101), "127.0.0.1:" + str(server.getsockname()[1]))
    fill(user.GetDlgItem(window, 102), "desktop")
    fill(user.GetDlgItem(window, 103), "test")
    send(window, 0x111, 1, 0)

    def click(dialog, control):
        handle = user.GetDlgItem(dialog, control)
        assert handle and user.IsWindowEnabled(handle)
        send(handle, 0xf5, 0, 0)

    def shortcuts():
        side_row(window, "shortcuts")
        dialog = owned_dialog(window, 1010)
        # Visibility alone can precede refresh() disabling the Send buttons.
        wait_for(lambda: value_of(user.GetDlgItem(dialog, 1017)))
        return dialog

    def choose(dialog, row, vk, modifiers=()):
        box = user.GetDlgItem(dialog, 1010 + row)
        click(dialog, 1010 + row)
        for modifier in modifiers:
            send(box, WM_KEYDOWN, modifier, 1)
        if vk in (5, 6):
            send(box, 0x20b, (vk - 4) << 16, 0)
            send(box, 0x20c, (vk - 4) << 16, 0)
        elif vk == "wheel":
            send(box, 0x20a, 120 << 16, 0)
        elif vk == "middle":
            send(box, 0x207, 16, 0)
            send(box, 0x208, 0, 0)
        else:
            key(box, vk)
        for modifier in reversed(modifiers):
            send(box, WM_KEYUP, modifier, 1)

    def binding(dialog, row):
        return value_of(user.GetDlgItem(dialog, 1010 + row))

    def chord(*symbols):
        for down, keys in ((1, symbols), (0, reversed(symbols))):
            for symbol in keys:
                got = message(peer)
                assert got == ("key", down, symbol), (got, down, symbol)

    def apple_menu():
        chord(0xffe4, 0xffbf)
        chord(0xff54)

    def side(button, where=None):
        if where is None:
            width, height = size(window)
            where = (height // 2 << 16) | (width // 2)
        send(window, 0x20b, button << 16, where)
        send(window, 0x20c, button << 16, where)

    def menu_commands():
        check_disabled(window, "text")
        for index, symbols in enumerate([(0xffeb, 0xff09), (0xffeb, 32), (0xffe7, 0xffeb, 0xff1b),
                                         (0xffc5,), (0xffc6,), (0xffc7,), (0xffc8,), (0xffe4, 0xffbf)]):
            dialog = shortcuts()
            assert binding(dialog, index) in ("仅菜单", "Menu only")
            click(dialog, 1020 + index)
            chord(*symbols)
        # Try opening the Apple menu without changing the saved preference.
        # No click or confirmation may follow the arrow.
        dialog = shortcuts()
        click(dialog, 1031)
        assert "F2" in value_of(user.GetDlgItem(dialog, 1002))
        snapshot(dialog, "shortcut-apple-menu")
        click(dialog, 1022)
        apple_menu()
        dialog = shortcuts()
        assert "Esc" in value_of(user.GetDlgItem(dialog, 1002))
        choose(dialog, 2, 0x72)
        click(dialog, 1031)
        click(dialog, 1051)
        assert not user.IsWindowVisible(user.GetDlgItem(dialog, 1031))
        click(dialog, 1)
        key(window, 0x72)
        apple_menu()
        key(window, 0x79)  # View only
        key(window, 0x72)
        dialog = shortcuts()
        assert not user.IsWindowEnabled(user.GetDlgItem(dialog, 1022))
        click(dialog, 1030)
        click(dialog, 2)  # Cancel discards both changes.
        key(window, 0x79)
        key(window, 0x72)
        apple_menu()
        dialog = shortcuts()
        click(dialog, 1030)
        assert "Esc" in value_of(user.GetDlgItem(dialog, 1002))
        click(dialog, 1)
        key(window, 0x72)
        chord(0xffc0)

    def bindings():
        dialog = shortcuts()
        assert binding(dialog, 0) in ("仅菜单", "Menu only")
        click(dialog, 1051)
        assert [binding(dialog, i) for i in range(5)] == ["F8", "F9", "F10", "F11", "Esc"]
        snapshot(dialog, "shortcut-view")
        click(dialog, 1052)
        assert [binding(dialog, i) for i in range(8)] == [
            "F12", "Ctrl + Tab", "Ctrl + Shift + Tab", "Ctrl + F4", "F6", "F7", "Ctrl + C", "Ctrl + V"]
        snapshot(dialog, "shortcut-tabs")
        click(dialog, 1050)
        choose(dialog, 0, 0x7c)  # no extended function keys
        assert binding(dialog, 0) in ("仅菜单", "Menu only")
        choose(dialog, 0, 0x79)  # conflict across groups
        assert binding(dialog, 0) in ("仅菜单", "Menu only")
        choose(dialog, 0, 0x71)
        normal_hint = value_of(user.GetDlgItem(dialog, 405))
        assert user.IsWindowEnabled(user.GetDlgItem(dialog, 1040))
        choose(dialog, 1, 0x71)
        assert binding(dialog, 0) == "F2"
        assert binding(dialog, 1) in ("仅菜单", "Menu only")
        assert not user.IsWindowEnabled(user.GetDlgItem(dialog, 1041))
        assert value_of(user.GetDlgItem(dialog, 405)) != normal_hint
        snapshot(dialog, "shortcut-conflict")
        choose(dialog, 1, ord("K"), (0x11, 0x10))
        assert binding(dialog, 1) == "Ctrl + Shift + K"
        assert user.IsWindowEnabled(user.GetDlgItem(dialog, 1041))
        assert value_of(user.GetDlgItem(dialog, 405)) == normal_hint
        choose(dialog, 3, 5)
        choose(dialog, 4, ord("J"))
        choose(dialog, 4, 0x1b)
        assert binding(dialog, 4) == "J"  # Esc cancels recording
        assert value_of(user.GetDlgItem(dialog, 405)) == normal_hint
        preview = user.GetDlgItem(dialog, 1033)
        preview_label = value_of(preview)
        click(dialog, 1033)
        key(preview, ord("J"))
        assert value_of(preview) == preview_label and "F9" in value_of(user.GetDlgItem(dialog, 405))
        assert binding(dialog, 4) == "J"
        choose(dialog, 5, 0x72)
        click(dialog, 1045)
        assert not user.IsWindowEnabled(user.GetDlgItem(dialog, 1045))
        assert binding(dialog, 4) == "J"
        snapshot(dialog, "shortcut-settings")
        click(dialog, 1051)
        assert not user.IsWindowEnabled(user.GetDlgItem(dialog, 1022))
        choose(dialog, 2, 6)
        click(dialog, 1022)
        assert binding(dialog, 2) == "F10"
        assert not user.IsWindowEnabled(user.GetDlgItem(dialog, 1022))
        choose(dialog, 2, 6)
        choose(dialog, 7, ord("P"))
        click(dialog, 1050)
        choose(dialog, 5, 0x79)  # F10 is now free
        choose(dialog, 6, "wheel", (0x10,))
        choose(dialog, 2, "middle")
        choose(dialog, 7, 0x72)
        click(dialog, 1)
        send(window, WM_KEYDOWN, 0x71, 1)
        send(window, WM_KEYDOWN, 0x71, 1 << 30)
        send(window, WM_KEYUP, 0x71, 1)
        chord(0xffeb, 0xff09)
        for modifier in (0x11, 0x10):
            send(window, WM_KEYDOWN, modifier, 1)
        key(window, ord("K"))
        for modifier in (0x10, 0x11):
            send(window, WM_KEYUP, modifier, 1)
        chord(0xffeb, 32)
        # The next unbound chord must still go through with its modifiers.
        send(window, WM_KEYDOWN, 0x11, 1)
        key(window, ord("Z"))
        send(window, WM_KEYUP, 0x11, 1)
        chord(0xffeb, ord("z"))
        width, height = size(window)
        center = (height // 2 << 16) | (width // 2)

        side(1, 1)
        side(1)
        chord(0xffc5)
        send(window, 0x207, 16, center)
        send(window, 0x208, 0, center)
        chord(0xffe7, 0xffeb, 0xff1b)
        dialog = shortcuts()
        click(dialog, 1031)
        click(dialog, 1)
        send(window, 0x207, 16, center)
        send(window, 0x208, 0, center)
        apple_menu()
        # The menu fallback only focuses the menu bar. No navigation or confirmation.
        key(window, 0x72)
        chord(0xffe4, 0xffbf)
        send(window, 0x20a, (120 << 16) | 4, screen_point(window, width // 2, height // 2))
        chord(0xffc8)
        key(window, ord("J"))
        chord(0xffc6)
        key(window, 0x79)
        chord(0xffc7)
        side(2)
        key(window, 0x72)
        key(window, 0x71)
        side(1)
        check_disabled(window, "text")
        dialog = shortcuts()
        assert not user.IsWindowEnabled(user.GetDlgItem(dialog, 1020))
        assert not user.IsWindowEnabled(user.GetDlgItem(dialog, 1027))
        click(dialog, 1030)
        click(dialog, 2)  # cancel restores all groups
        side(2)
        dialog = shortcuts()
        assert binding(dialog, 0) == "F2"
        assert binding(dialog, 7) == "F3"
        click(dialog, 1030)
        assert binding(dialog, 7) in ("仅菜单", "Menu only")
        click(dialog, 1051)
        assert binding(dialog, 2) == "F10"
        click(dialog, 1)
        key(window, 0x71)
        chord(0xffbf)

    def sharing():
        settings = open_settings(window)
        click(settings, 211)
        click(settings, 1)
        dialog = shortcuts()
        click(dialog, 1052)
        choose(dialog, 0, 0x70)
        choose(dialog, 1, 0x71)
        choose(dialog, 3, 0x72)
        choose(dialog, 4, 0x73)
        choose(dialog, 5, 0x74)
        choose(dialog, 6, 5)
        choose(dialog, 7, 6)
        click(dialog, 1)
        key(window, 0x7b)
        chord(0xffc9)  # The original F12 goes through to the Mac.
        key(window, 0x70)
        other = wait_for(lambda: visible(proc.pid, window))
        wait_for(lambda: user.GetDlgItem(other, 101))
        key(other, 0x71)
        wait_for(lambda: user.IsWindowVisible(window))
        key(window, 0x71)
        wait_for(lambda: user.IsWindowVisible(other))
        key(other, 0x72)
        wait_for(lambda: user.IsWindowVisible(window))
        key(window, 0x75)
        chord(0xffc3)
        key(window, 0x73)
        send_update(reply(request(peer), "first"))
        wait_for(lambda: user.RemovePropW(window, "CorgiDeskTestCopied"))
        key(window, 0x74)
        assert message(peer) == ("send", archive("first"))
        send_update(reply(request(peer), "first"))
        time.sleep(0.15)
        side(1)
        assert message(peer) == ("key", 1, 0xffeb)
        send_update(reply(request(peer), "first"))
        chord(ord("c"))
        assert message(peer) == ("key", 0, 0xffeb)
        send_update(reply(request(peer), "second"))
        wait_for(lambda: user.RemovePropW(window, "CorgiDeskTestCopied"))
        side(2)
        assert message(peer) == ("send", archive("second"))
        assert user.RemovePropW(window, "CorgiDeskTestFocusChecked")
        send_update(reply(request(peer), "second"))
        wait_for(lambda: user.GetPropW(window, "CorgiDeskTestFocusChecked"))
        chord(0xffeb, ord("v"))
        dialog = shortcuts()
        click(dialog, 1030)
        click(dialog, 1)
        sample = "十二月报表 2026\r\n已确认。骑行🙂计划，甲𠮷乙"
        plain = sample.replace("\r\n", "\n")
        mismatches = {
            "mismatch": "other text",
            "missing_emoji": plain.replace("🙂", ""),
            "missing_han": plain.replace("𠮷", ""),
        }
        for result in ("cancel", *mismatches, "inactive", "success"):
            side_row(window, "text")
            dialog = owned_dialog(window, 402)
            text = user.GetDlgItem(dialog, 402)
            assert not value_of(text)
            if result == "cancel":
                fill(text, "汉" * 22000)
                click(dialog, 1)
                assert not user.GetWindowLongW(text, -16) & 0x800
            fill(text, sample)
            click(dialog, 1)
            assert value_of(text) == sample and user.GetWindowLongW(text, -16) & 0x800  # ES_READONLY
            if result == "cancel":
                snapshot(dialog, "text-preview")
                click(dialog, 701)
                assert value_of(text) == sample and not user.GetWindowLongW(text, -16) & 0x800
                click(dialog, 2)
                continue
            click(dialog, 1)
            assert message(peer) == ("send", archive(plain))
            token = request(peer)
            if result == "inactive":
                assert user.SetPropW(window, "CorgiDeskTestInactive", 1)
            assert user.RemovePropW(window, "CorgiDeskTestFocusChecked")
            send_update(reply(token, mismatches.get(result, plain)))
            wait_for(lambda: user.GetPropW(window, "CorgiDeskTestFocusChecked"))
            if result == "inactive":
                assert user.RemovePropW(window, "CorgiDeskTestInactive")
            if result == "success":
                chord(0xffeb, ord("v"))
            key(window, 0x25)
            chord(0xff51)  # no extra Return or paste

    cases = {"shortcut_menu_ui": menu_commands, "shortcuts_ui": bindings, "shortcut_sharing_ui": sharing}
    with active_desktop(server) as (peer, send_update):
        wait_for_desktop(window)
        time.sleep(0.15)
        if scenario is None:
            # Keep the single-connection workflow for a direct run.
            for case in cases.values():
                case()
        else:
            cases[scenario]()
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 101)))
    send(window, 0x10, 0, 0)
    assert proc.wait(timeout=5) == 0


if __name__ == "__main__":
    assert Path(sys.argv[1]).name.lower() == "clipboard_fixture.exe"
    with closing(listener()) as server, tempfile.TemporaryDirectory() as folder:
        proc = launch_viewer(sys.argv[1], quiet_environment(folder))
        try:
            exercise(proc, server, sys.argv[3] if len(sys.argv) > 3 else None)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
