"""Two encrypted Apple peers. Only the local memory-clipboard fixture is allowed."""
from contextlib import closing
import ctypes as c
from ctypes import wintypes as w
from pathlib import Path
from struct import pack, unpack
import sys
import tempfile
import time

from access_ui import accessible
from apple_peer import FRAME, archive, message, reply, request
from history_ui import endpoint
from loopback import listener, read, secure_desktop
from paste_ui import control
from ui_smoke import (paint_controls, toolbar_point, wait_for_keyboard, fill, find_viewer, home_click, key, menu_items, mouse, owned_dialog, quiet_environment,
                      screen_point, send, size, snapshot, user, value_of, wait_for, wait_for_desktop)
from ui_viewer import launch_viewer


def visible(pid, other):
    win = None
    owner = w.DWORD()
    while True:
        win = user.FindWindowExW(None, win, "CorgiDeskViewer", None)
        if not win:
            return None
        user.GetWindowThreadProcessId(win, c.byref(owner))
        if pid == owner.value and win != other and user.IsWindowVisible(win):
            return win


def tap(win, x, y=22, post=False):
    scale = user.GetDpiForWindow(win) / 96
    width = size(win)[0]
    px = round(x * scale) + (width if x < 0 else 0)
    py = round(y * scale)
    if post:
        user.PostMessageW(win, 0x201, 1, py << 16 | px)
        user.PostMessageW(win, 0x202, 0, py << 16 | px)
    else:
        mouse(win, px, py)


def check_tab_frame(win, home=False):
    width = size(win)[0]
    scale = width / 840 if home else user.GetDpiForWindow(win) / 96
    span = 44 if home or width / scale >= 1180 else 40 if width / scale >= 940 else 34

    def hit(offset, y):
        point = screen_point(win, width - round(offset * scale), round(y * scale))
        return send(win, 0x84, 0, point)

    assert hit(span / 2, 22) == 20, "Close window belongs on the tab row"
    assert hit(span * (1.5 if home else 2.5), 22) == 8, "Minimize belongs on the tab row"
    if home:
        assert hit(74, 44 + 36) == 1, "Language stays aligned with the form header"
        assert hit(162, 44 + 36) == 1, "Help remains accessible beside Language"
    else:
        assert hit(span * 1.5, 22) == 9, "Keep the native snap target"
    assert hit(span / 2, 44 + 27) not in (8, 9, 20), "Second row cannot close the window"


def accept(win, yes):
    dialog = owned_dialog(win, 402)
    text = value_of(user.GetDlgItem(dialog, 402))
    assert send(dialog, 0x400, 0, 0) & 0xffff == 2, "Enter must keep the current session"
    assert "test-secret" not in text
    send(user.GetDlgItem(dialog, 1 if yes else 2), 0xf5, 0, 0)
    wait_for(lambda: not user.IsWindow(dialog))
    return text


def form(win, server, account="desktop"):
    for i, value in enumerate([endpoint(server), account, "test-secret"]):
        fill(user.GetDlgItem(win, 101 + i), value)


def start(win, sock, user_name=b"desktop"):
    conn = secure_desktop(sock, "mac", 16, 16, commands={11, 31, 33, 34}, clipboard=True,
                          username=user_name, password=b"test-secret")
    conn.send_record(FRAME)
    wait_for_desktop(win)
    wait_for(lambda: value_of(win).endswith("CorgiDesk") and "127." in value_of(win))
    time.sleep(0.15)
    return conn


def letter(peer, char):
    assert [message(peer), message(peer)] == [("key", i, ord(char)) for i in (1, 0)]


def check_tab_shortcuts(first, second, a, b):
    # These switches start on the remote desktop, with no local toolbar focus.
    for old, new, modifiers in ((second, first, (0x11, 0x10)), (first, second, (0x11,))):
        wait_for_keyboard(old)
        for vk in modifiers:
            send(old, 0x100, vk, 1)
        key(old, 0x09)
        wait_for(lambda: user.IsWindowVisible(new))
        wait_for_keyboard(new)
        for vk in reversed(modifiers):
            send(new, 0x101, vk, 1)
        key(new, ord("R"))
    key(second, ord("T"))
    # No modifier from either switch may be queued on the previous Mac.
    actual = [message(b) for _ in range(4)]
    assert actual == [("key", down, ord(ch)) for ch in "rt" for down in (1, 0)], actual
    tap(second, 85)
    wait_for_keyboard(first)
    key(first, ord("S"))
    actual = [message(a) for _ in range(4)]
    assert actual == [("key", down, ord(ch)) for ch in "rs" for down in (1, 0)], actual
    # An ordinary remote chord and a standalone modifier must still work.
    control(first, "Z")
    key(first, 0x10)
    actual = [message(a) for _ in range(6)]
    assert actual == [("key", 1, 0xffeb), ("key", 1, ord("z")), ("key", 0, ord("z")),
                      ("key", 0, 0xffeb), ("key", 1, 0xffe1), ("key", 0, 0xffe1)], actual
    tap(first, 335)
    wait_for_keyboard(second)


def check_sidebar_switch(first, second):
    def sharing(win, checked, enabled):
        wait_for_keyboard(win)
        key(win, 0x24)  # Home -> Close
        key(win, 0x28)  # View only
        key(win, 0x28)  # Clipboard and files
        assert user.PostMessageW(win, 0x100, 0x0d, 1)
        assert user.PostMessageW(win, 0x101, 0x0d, 1)
        dialog = owned_dialog(win, 211)
        share = user.GetDlgItem(dialog, 211)
        assert bool(user.IsWindowEnabled(share)) == enabled
        assert bool(send(share, 0xf0, 0, 0)) == checked
        send(user.GetDlgItem(dialog, 2), 0xf5, 0, 0)
        wait_for_keyboard(win)

    key(second, 0x79)
    mouse(second, *toolbar_point(second, "tabbed_sidebar"))
    paint_controls(second)
    time.sleep(0.2)
    snapshot(second, "tabs-view-only")
    sharing(second, False, False)
    # Keyboard navigation is local even while switching to the other Mac.
    send(second, 0x100, 0x11, 1)
    key(second, 0x09)
    wait_for(lambda: user.IsWindowVisible(first))
    send(first, 0x101, 0x11, 1)
    paint_controls(first)
    snapshot(first, "tabs-sharing")
    sharing(first, True, True)
    tap(first, 350)
    wait_for(lambda: user.IsWindowVisible(second))
    paint_controls(second)
    sharing(second, False, False)
    key(second, 0x1b)
    key(second, 0x79)


def check_account_menu(pid, first, guest, server):
    def new_tab(current):
        key(current, 0x7b)
        window = wait_for(lambda: visible(pid, current))
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 101)))
        return window

    # The first "desktop" session shares the clipboard. Open another without sharing.
    private = new_tab(guest)
    form(private, server)
    user.PostMessageW(private, 0x111, 1, 0)
    diff = accept(private, True)
    assert "共享" in diff or "Sharing" in diff
    with closing(server.accept()[0]) as sock:
        start(private, sock)
        current = private
        for choice, account, target in ((1, "desktop", first), (3, "desktop", private), (2, "guest", guest)):
            label = menu_items(new_tab(current), "tab_list", select=choice)
            assert account in label and endpoint(server) in label, label
            assert "控制" in label or "Control" in label, label
            assert "已连接" in label or "Connected" in label, label
            if target == first:
                assert "共享开启" in label or "Sharing on" in label, label
            if target == private:
                assert "共享关闭" in label or "Sharing off" in label, label
            wait_for(lambda: user.IsWindowVisible(target))
            current = target


def check_files(win, peer, other, other_peer):
    def record(command):
        kind = read(peer, 1)
        while kind in (b"\5", b"\3"):
            read(peer, 5 if kind == b"\5" else 9)
            kind = read(peer, 1)
        kind, n, version, cmd, tx = unpack(">HIHHI", kind + read(peer, 13))
        assert (kind, version, cmd) == (0x2200, 1, command)
        return tx, read(peer, n - 8)

    def receive(name):
        tx, _ = record(2)
        assert record(100)[0] == tx
        assert record(101)[1].endswith(name.encode() + b"\0")
        assert record(102)[1][4:] == b"test"
        assert record(104)[0] == tx
        return pack(">HIHHIH", 0x2200, 10, 1, 200, tx, 0)

    assert user.SetPropW(win, "CorgiDeskTestFiles", 1)
    control(win, "V")
    assert [message(peer), message(peer)] == [("key", i, 0xffeb) for i in (1, 0)]
    review = owned_dialog(win, 403)
    send(user.GetDlgItem(review, 1), 0xf5, 0, 0)
    ack = receive("one file.bin")
    tap(win, 292, post=True)  # Close the uploading tab. Keep is the default.
    assert "one file.bin" in accept(win, False)
    tap(win, 335)
    wait_for(lambda: user.IsWindowVisible(other))
    key(other, ord("R"))
    letter(other_peer, "r")
    peer.send_record(ack)
    peer.send_record(receive("文件.txt"))
    assert user.IsWindowVisible(other) and not user.IsWindowVisible(win)


def exercise(proc, one, two):
    first = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(first, 101))
    time.sleep(0.2)
    form(first, one)
    home_click(first, "clipboard")
    send(first, 0x111, 1, 0)
    with closing(one.accept()[0]) as sock:
        a = start(first, sock)
        key(first, 0x75)
        a.send_record(reply(request(a), "sample"))
        wait_for(lambda: user.RemovePropW(first, "CorgiDeskTestCopied"))
        # With no second tab, Ctrl+Tab remains a normal remote chord.
        send(first, 0x100, 0x11, 1)
        key(first, 0x09)
        send(first, 0x101, 0x11, 1)
        chord = [message(a) for _ in range(4)]
        assert chord == [("key", 1, 0xffeb), ("key", 1, 0xff09), ("key", 0, 0xff09), ("key", 0, 0xffeb)], chord
        send(first, 0x100, ord("A"), 1)
        assert message(a) == ("key", 1, ord("a"))
        key(first, 0x7b)  # F12, new tab
        second = wait_for(lambda: visible(proc.pid, first))
        assert message(a) == ("key", 0, ord("a"))
        assert not user.IsWindowVisible(first)
        wait_for(lambda: user.GetDlgItem(second, 101))
        time.sleep(0.15)
        check_tab_frame(second, home=True)
        for option, name in ((509, "Mac 登录密码"), (510, "Mac login password")):
            menu_items(second, "language", select=option)
            assert menu_items(second, "language", checked=True) == {option}
            for tab in (first, second):
                assert accessible(user.GetDlgItem(tab, 103))[0] == name
        menu_items(second, "language", select=508)
        # A short work area can hide the height difference between a plain form and a tabbed form.
        width, height = size(second)
        frame = w.RECT()
        assert user.GetWindowRect(second, c.byref(frame))
        outer = frame.bottom - frame.top - height + round(550 * width / 840)
        assert user.SetWindowPos(second, None, 0, 0, frame.right - frame.left, outer, 0x16)
        paint_controls(second)
        form(second, one)
        # The form controls move below the tab strip, including the sharing checkbox.
        home_click(second, "clipboard")
        fill(user.GetDlgItem(second, 103), "")
        user.PostMessageW(second, 0x111, 1, 0)
        wait_for(lambda: user.IsWindowVisible(first))  # Matching permissions return directly.
        tap(first, 335)
        wait_for(lambda: user.IsWindowVisible(second))
        home_click(second, "read_only")
        user.PostMessageW(second, 0x111, 1, 0)
        diff = accept(second, False)
        assert "权限" in diff or "Control" in diff
        assert not user.IsWindowVisible(first)
        home_click(second, "read_only")
        form(second, two, "reader")
        user.PostMessageW(second, 0x111, 1, 0)
        diff = accept(second, True)
        assert ("端口" in diff or "Port" in diff) and ("账号" in diff or "Account" in diff)
        with closing(two.accept()[0]) as sock2:
            b = start(second, sock2, b"reader")
            check_tab_frame(second)
            snapshot(second, "tabs")
            check_tab_shortcuts(first, second, a, b)
            check_sidebar_switch(first, second)
            menu_items(second, "tabbed_remote", select=82)
            target = accept(second, False)
            assert endpoint(two) in target and "reader" in target and endpoint(one) not in target
            menu_items(second, "tabbed_leave", select=3)
            tap(second, 85)
            wait_for(lambda: user.IsWindowVisible(first))
            # Closing the group must bring the protected tab back for review.
            user.PostMessageW(first, 0x10, 0, 0)
            wait_for(lambda: user.IsWindowVisible(second) and not user.IsWindowVisible(first))
            assert 3 in menu_items(second, "tabbed_leave", checked=True)
            menu_items(second, "tabbed_leave", select=3)
            key(first, ord("X"))  # Delayed message to a hidden tab must be discarded.
            key(second, ord("B"))
            letter(b, "b")
            for i in range(10):
                tap(second, 85)
                wait_for(lambda: user.IsWindowVisible(first))
                tap(first, 335)
                wait_for(lambda: user.IsWindowVisible(second))
            a.send_record(FRAME)
            b.send_record(FRAME)
            tap(second, 85)
            key(first, ord("D"))
            letter(a, "d")
            control(first, "V")
            assert message(a) == ("key", 1, 0xffeb)
            assert message(a) == ("send", archive("sample"))
            token = request(a)
            assert message(a) == ("key", 0, 0xffeb)
            tap(first, 335)
            a.send_record(reply(token, "sample"))
            tap(second, -189)  # Move the current tab to its own window.
            wait_for(lambda: user.IsWindowVisible(first) and user.IsWindowVisible(second))
            tap(second, -189)
            wait_for(lambda: not user.IsWindowVisible(first) and user.IsWindowVisible(second))
            # Click the native window X at a compact width, with two active sessions.
            scale = user.GetDpiForWindow(second) / 96
            assert user.SetWindowPos(second, None, 0, 0, round(680 * scale), round(450 * scale), 0x16)
            check_tab_frame(second)
            x, y = size(second)[0] - round(17 * scale), round(22 * scale)
            send(second, 0xa1, 20, screen_point(second, x, y))
            user.PostMessageW(second, 0x202, 0, (y << 16) | x)
            listed = accept(second, False)
            assert endpoint(one) in listed and endpoint(two) in listed
            assert user.SetWindowPos(second, None, 0, 0, round(1280 * scale), round(700 * scale), 0x16)
            tap(second, 85)
            key(first, ord("E"))
            letter(a, "e")  # No replay of the old paste.
            a.send_record(FRAME)
            b.send_record(FRAME)
            check_files(first, a, second, b)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(second, 101)))
        # The native fields can appear before the form paints its tab buttons.
        # Wait until Windows recognizes the client area at the close button.
        scale = size(second)[0] / 840
        x, y = round(556 * scale), round(22 * scale)
        wait_for(lambda: send(second, 0x84, 0, screen_point(second, x, y)) == 1)  # HTCLIENT
        mouse(second, x, y)
        wait_for(lambda: not user.IsWindow(second) and user.IsWindowVisible(first))
        key(first, ord("Z"))
        letter(a, "z")
        a.send_record(FRAME)
        key(first, 0x75)
        token = request(a)
        tap(first, 62, 27)  # The viewer's plus opens a separate blank form.
        third = wait_for(lambda: visible(proc.pid, first))
        wait_for(lambda: user.GetDlgItem(third, 101))
        a.send_record(reply(token, "late"))
        time.sleep(0.15)
        assert not user.GetPropW(first, "CorgiDeskTestCopied")
        form(third, one, "guest")
        home_click(third, "read_only")
        user.PostMessageW(third, 0x111, 1, 0)
        diff = accept(third, True)
        assert ("账号" in diff or "Account" in diff) and ("共享" in diff or "Sharing" in diff)
        with closing(one.accept()[0]) as guest:
            same_host = start(third, guest, b"guest")
            key(third, ord("Q"))  # Must not be delivered in view-only mode.
            snapshot(third, "same-host")
            key(third, 0x79)
            check_account_menu(proc.pid, first, third, one)
            key(third, ord("S"))
            letter(same_host, "s")
            key(third, 0x79)
            tap(third, 85)
            key(first, ord("V"))
            letter(a, "v")
            # A hidden session ends without surfacing its login form.
        wait_for(lambda: value_of(third) == "CorgiDesk")
        assert not user.IsWindowVisible(third) and user.IsWindowVisible(first)
        user.PostMessageW(first, 0x10, 0, 0)
        assert endpoint(one) in accept(first, True)
        assert proc.wait(timeout=5) == 0


if __name__ == "__main__":
    if Path(sys.argv[1]).name.lower() != "clipboard_fixture.exe":
        raise RuntimeError("Use the memory clipboard fixture only")
    with closing(listener()) as one, closing(listener()) as two, tempfile.TemporaryDirectory() as folder:
        for name in ("one file.bin", "文件.txt"):
            (Path(folder) / name).write_bytes(b"test")
        proc = launch_viewer(sys.argv[1], quiet_environment(folder), activate=True)
        try:
            exercise(proc, one, two)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
