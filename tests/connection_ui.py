"""Check the target, diagnostics privacy, and manual reconnection in one viewer."""
from contextlib import closing
from pathlib import Path
from struct import pack
import select
import sys
import tempfile
import time

from apple_desktop import encodings, pushing
from apple_peer import FRAME, message
from devices_ui import button, click
from loopback import handshake, listener, read, secure_desktop
from ui_smoke import (WM_LBUTTONDOWN, WM_LBUTTONUP, check_dialog, fill, find_viewer,
                      home_click, key, menu_items, owned_dialog, quiet_environment, send,
                      size, snapshot, user, value_of, wait_for, wait_for_desktop, wait_for_keyboard)
from ui_viewer import launch_viewer


def check_before_login(window, field, server, target):
    # The only peer in this test is the local listener. No account is needed.
    fill(field(101), target)
    click(window, 166, 151)
    panel = owned_dialog(window, 402)

    def text(item):
        return value_of(user.GetDlgItem(panel, item))

    def finished(zh, en):
        wait_for(lambda: user.IsWindowEnabled(user.GetDlgItem(panel, 1)))
        assert zh in text(401) or en in text(401), text(401)
        assert target in text(402)
        assert "身份" in text(405) or "identity" in text(405)

    with closing(server.accept()[0]) as sock:
        sock.settimeout(5)
        sock.sendall(b"RFB 003.")
        time.sleep(0.15)
        assert not user.IsWindowEnabled(user.GetDlgItem(panel, 1))
        sock.sendall(b"889\n")
        assert not sock.recv(1), "A connection check sent data to the server"
        finished("收到 Mac 屏幕共享响应", "Mac Screen Sharing responded")
        assert text(1) in ("返回填写账号", "Enter user")
        wait_for(lambda: not user.IsWindowVisible(user.GetDlgItem(panel, 2)))
        wait_for_keyboard(user.GetDlgItem(panel, 1))
        snapshot(panel, "preflight-ok")
    # Exercise the modal default through its message loop. Enter must not submit the login form.
    assert user.PostMessageW(user.GetDlgItem(panel, 1), 0x100, 0x0d, 1)
    wait_for(lambda: not user.IsWindow(panel))
    wait_for_keyboard(field(102))
    click(window, 166, 151)
    panel = owned_dialog(window, 402)
    with closing(server.accept()[0]) as sock:
        sock.sendall(b"RFB 003.008\n")
        finished("服务不兼容", "Incompatible service")
        assert user.IsWindowVisible(user.GetDlgItem(panel, 2))
        assert text(1) in ("重新测试", "Test again")
        assert not sock.recv(1)
    button(panel, 1)
    with closing(server.accept()[0]) as sock:
        sock.sendall(b"RFB ")
    finished("对方提前断开", "Connection closed early")
    button(panel, 1)
    with closing(server.accept()[0]) as sock:
        finished("响应超时", "Response timed out")
        assert not sock.recv(1)
    button(panel, 2)
    fill(field(102), "private-user")
    fill(field(103), "private-password")
    click(window, 166, 151)
    panel = owned_dialog(window, 402)
    with closing(server.accept()[0]) as sock:
        sock.settimeout(2)
        assert all("private-" not in text(i) for i in (401, 402, 405))
        button(panel, 2)
        assert not sock.recv(1), "Closing the check must cancel it promptly"
    click(window, 166, 151)
    panel = owned_dialog(window, 402)
    with closing(server.accept()[0]) as sock:
        # The disabled parent can still receive a programmatic edit.
        fill(field(101), "127.0.0.1:5901" if target != "127.0.0.1:5901" else "127.0.0.1:5902")
        wait_for(lambda: not user.IsWindow(panel))
        assert not sock.recv(1)
    assert not value_of(field(103))
    fill(field(101), "")
    fill(field(102), "")


def exercise(proc, server, profile):
    window = wait_for(lambda: find_viewer(proc.pid))
    field = lambda i: user.GetDlgItem(window, i)
    wait_for(lambda: field(101))
    time.sleep(0.12)
    target = "127.0.0.1:" + str(server.getsockname()[1])
    account, password = "private-user", "private-password"
    long_target = "[0000:0000:0000:0000:0000:0000:0000:0001]:5901"
    def has_review_link(name):
        scale = size(window)[0] / 840
        pixel = snapshot(window, name)
        colors = {pixel(round(x * scale), round(y * scale))
                  for x in range(186, 280, 2) for y in range(143, 160, 2)}
        return len(colors) > 1

    assert not has_review_link("target-empty"), "Nothing to review until there is an address"
    check_before_login(window, field, server, target)
    for name in ("history.txt", "devices.dat"):
        assert not (Path(profile) / "CorgiDesk" / name).exists(), "Preflight saved a target"
    fill(field(101), long_target)
    assert has_review_link("target-entered"), "Keep verification visible for long endpoints"
    fill(field(102), account)
    fill(field(103), password)
    user.PostMessageW(window, 0x111, 1, 0)
    review = owned_dialog(window, 402)
    text = value_of(user.GetDlgItem(review, 402))
    assert long_target in text and account in text and password not in text
    assert "VPN" in text and "TCP" in text and "UDP" in text, text
    send(user.GetDlgItem(review, 2), 0xf5, 0, 0)
    wait_for(lambda: not user.IsWindow(review))
    assert user.IsWindowEnabled(field(101))
    fill(field(101), target)
    fill(field(102), account)
    fill(field(103), password)

    def click_panel(x, y, viewer):
        scale = user.GetDpiForWindow(window) / 96 if viewer else size(window)[0] / 840
        point = (round(y * scale) << 16) | round(x * scale)
        user.PostMessageW(window, WM_LBUTTONDOWN, 1, point)
        user.PostMessageW(window, WM_LBUTTONUP, 0, point)
        return owned_dialog(window, 402)

    def open_panel(x, y, name, viewer=False):
        dialog = click_panel(x, y, viewer)
        check_dialog(window, dialog, cancel=2 if name == "target" else 701)
        time.sleep(0.2)
        snapshot(dialog, name)
        text = value_of(user.GetDlgItem(dialog, 402))
        if name == "end-details":
            heading = value_of(user.GetDlgItem(dialog, 401))
            assert "Mac 已结束共享" in heading or "Mac ended sharing" in heading, heading
            assert "到期" in text or "expired" in text, text
        if name == "target":
            assert target in text and account in text and password not in text
        else:
            assert "CorgiDesk" in text and "Windows" in text and "ms" in text
            for private in ("127.0.0.1", account, password, "Users", "Downloads"):
                assert private not in text, text
            assert not user.GetPropW(window, "CorgiDeskTestCopied")
            send(user.GetDlgItem(dialog, 701), 0xf5, 0, 0)
            assert user.GetPropW(window, "CorgiDeskTestCopied")
            assert user.RemovePropW(window, "CorgiDeskTestCopied")
        send(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))
        return text

    open_panel(234, 151, "target")
    send(window, 0x111, 1, 0)
    with closing(server.accept()[0]) as sock:
        wait_for(lambda: not user.IsWindowEnabled(field(103)))
        snapshot(window, "connecting")
        assert not handshake(sock, "denied", 16, 16)
    wait_for(lambda: user.IsWindowEnabled(field(103)))
    assert not send(field(103), 0x0e, 0, 0)
    snapshot(window, "account-error")
    assert "AUTH" in open_panel(104, 527, "auth-details")
    # A different short endpoint still requires review after a login attempt.
    other = "127.0.0.1:5902" if target != "127.0.0.1:5902" else "127.0.0.1:5903"
    fill(field(101), other)
    fill(field(102), account)
    fill(field(103), password)
    user.PostMessageW(window, 0x111, 1, 0)
    review = owned_dialog(window, 402)
    assert other in value_of(user.GetDlgItem(review, 402))
    # A nested message loop must not allow authenticating a different target.
    fill(field(101), target)
    send(user.GetDlgItem(review, 1), 0xf5, 0, 0)
    wait_for(lambda: not user.IsWindow(review))
    assert user.IsWindowEnabled(field(103)) and not value_of(field(103))
    fill(field(102), account)
    home_click(window, "language")
    home_click(window, "clipboard")

    for attempt in range(2):
        fill(field(103), password)
        send(window, 0x111, 1, 0)
        with closing(server.accept()[0]) as sock:
            peer = secure_desktop(sock, "mac", 16, 16, commands={9, 31, 33, 34}, clipboard=True,
                                  username=account.encode(), password=password.encode())
            peer.send_record(FRAME)
            assert read(peer, 16) == pushing(16, 16)
            wait_for_desktop(window)
            time.sleep(0.25)
            assert bool(user.GetWindowLongW(window, -20) & 0x10) == (attempt == 0)
            if not attempt:
                key(window, 0x78)  # F9
                menu_items(window, "quality", select=2)
                encodings(peer, "full")
                assert read(peer, 10) == pack(">BB4H", 3, 0, 0, 0, 16, 16)
                peer.send_record(FRAME)
                time.sleep(1.1)
                text = open_panel(110, 38, "live-details", viewer=True)
                assert "16 × 16" in text and "100%" in text and "fps" in text
                assert "TCP RTT" in text and "RTP" not in text, text
                assert any("TCP RTT" in line for line in text.splitlines()[:8]), text
                assert "解码" in text or "Decode" in text, text
                assert "绘制" in text or "render" in text, text
                key(window, 0x79)  # Keep View only across the network failure.
            else:
                encodings(peer, "full")
                assert read(peer, 10) == pack(">BB4H", 3, 0, 0, 0, 16, 16)
                assert "100%" in open_panel(110, 38, "reconnected-details", viewer=True)
                key(window, 0x25)  # Must not reach the Mac while still in View only.
                key(window, 0x79)
                assert not (user.GetWindowLongW(window, -20) & 0x10)
                key(window, 0x75)
                assert message(peer) == ("key", 1, 0xffc3)
                assert message(peer) == ("key", 0, 0xffc3)
                # Leave details open when the Mac ends the session.
                details = click_panel(110, 38, True)
                peer.send_record(pack(">BBHHH", 20, 0, 4, 1, 1))
                assert not peer.recv(1)
                wait_for(lambda: not user.IsWindow(details))
                assert not user.GetPropW(window, "CorgiDeskTestCopied")
        wait_for(lambda: user.IsWindowVisible(field(103)) and user.IsWindowEnabled(field(103)))
        assert value_of(field(101)) == target and value_of(field(102)) == account
        assert not send(field(103), 0x0e, 0, 0)
        snapshot(window, "remote-end" if attempt else "disconnected")
        text = open_panel(104, 527, "end-details" if attempt else "disconnect-details")
        assert ("REMOTE_END" if attempt else "CLOSED") in text
        assert not select.select([server], [], [], .3)[0], "No automatic login after disconnect"
    # No app restart after a remote end. The user must provide the password again.
    fill(field(103), password)
    send(window, 0x111, 1, 0)
    with closing(server.accept()[0]) as sock:
        peer = secure_desktop(sock, "mac", 16, 16, commands={9, 31, 33, 34}, clipboard=True,
                              username=account.encode(), password=password.encode())
        peer.send_record(FRAME)
        assert read(peer, 16) == pushing(16, 16)
        wait_for_desktop(window)
        assert find_viewer(proc.pid) == window
        assert not user.GetWindowLongW(window, -20) & 0x10
    wait_for(lambda: user.IsWindowVisible(field(103)) and user.IsWindowEnabled(field(103)))
    send(window, 0x10, 0, 0)
    assert proc.wait(timeout=5) == 0


if __name__ == "__main__":
    if Path(sys.argv[1]).name.lower() != "clipboard_fixture.exe":
        raise RuntimeError("This test requires the memory clipboard fixture")
    with closing(listener()) as server, tempfile.TemporaryDirectory() as folder:
        proc = launch_viewer(sys.argv[1], quiet_environment(folder), activate=True)
        try:
            exercise(proc, server, folder)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
