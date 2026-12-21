"""The wake request stays in the test process. Only the TCP probe uses loopback."""
from contextlib import closing
from pathlib import Path
import socket
import sys
import tempfile
import time

from devices_ui import button, click, open_devices
from history_ui import endpoint, login, viewer
from loopback import listener
from ui_smoke import fill, key, menu_items, owned_dialog, send, snapshot, user, value_of, wait_for


def cache(folder):
    data = Path(folder) / "CorgiDesk"
    capture = data / "wake-capture.bin"
    detected, correction = "02:12:34:56:78:9A", "02:AB:CD:EF:00:01"
    with closing(listener()) as server, viewer(folder) as win:
        fill(user.GetDlgItem(win, 101), endpoint(server))
        click(win, 350, 434)
        editor = owned_dialog(win, 801)
        fill(user.GetDlgItem(editor, 801), "Studio")
        button(editor, 1)
        wait_for((data / "devices.dat").exists)
        neighbor = data / "wake-neighbor.txt"
        neighbor.write_text(detected)
        fill(user.GetDlgItem(win, 102), "alice")
        login(win, server, ok=False)
        open_devices(win)
        click(win, 700, 216)
        editor = owned_dialog(win, 801)
        assert not value_of(user.GetDlgItem(editor, 815)), "A failed login learned a MAC"
        button(editor, 2)
        key(win, 0x1b)
        login(win, server)
        open_devices(win)
        click(win, 700, 216)
        editor = owned_dialog(win, 801)
        assert value_of(user.GetDlgItem(editor, 815)) == detected
        fill(user.GetDlgItem(editor, 801), "Studio renamed")
        button(editor, 1)
        menu_items(win, "device_more", select=5)
        panel = owned_dialog(win, 402)
        assert value_of(user.GetDlgItem(panel, 402)) == detected
        source = value_of(user.GetDlgItem(panel, 404))
        assert "自动" in source or "Detected" in source, source
        fill(user.GetDlgItem(panel, 402), correction)
        button(panel, 2)
        click(win, 700, 216)
        editor = owned_dialog(win, 801)
        assert value_of(user.GetDlgItem(editor, 815)) == detected
        fill(user.GetDlgItem(editor, 815), "010000000000")
        button(editor, 1)
        assert user.IsWindow(editor)
        fill(user.GetDlgItem(editor, 815), correction.lower().replace(":", ""))
        button(editor, 1)
        menu_items(win, "device_more", select=5)
        panel = owned_dialog(win, 402)
        assert value_of(user.GetDlgItem(panel, 402)) == correction
        button(panel, 2)
        key(win, 0x1b)
        login(win, server)
        open_devices(win)
        menu_items(win, "device_more", select=5)
        panel = owned_dialog(win, 402)
        assert not value_of(user.GetDlgItem(panel, 402)), "A conflict silently chose an address"
        assert user.IsWindowVisible(user.GetDlgItem(panel, 406))
        snapshot(panel, "wake-conflict")
        button(panel, 2)
        click(win, 700, 216)
        editor = owned_dialog(win, 801)
        button(editor, 817)  # Clear explicitly, including both candidates.
        button(editor, 1)
        key(win, 0x1b)
        login(win, server)
        open_devices(win)
        click(win, 700, 216)
        editor = owned_dialog(win, 801)
        assert not value_of(user.GetDlgItem(editor, 815))
        fill(user.GetDlgItem(editor, 815), correction)
        button(editor, 1)
        assert not capture.exists()
        neighbor.unlink()
        assert not (data / "history.txt").exists()
    with viewer(folder, keep_center=True) as win:
        click(win, 700, 216)
        editor = owned_dialog(win, 801)
        assert not value_of(user.GetDlgItem(editor, 815)), "The temporary address survived a restart"
        button(editor, 2)


def exercise(folder, server):
    data = Path(folder) / "CorgiDesk"
    capture = data / "wake-capture.bin"
    target = endpoint(server)
    with viewer(folder) as win:
        fill(user.GetDlgItem(win, 101), target)
        click(win, 350, 434)
        editor = owned_dialog(win, 801)
        fill(user.GetDlgItem(editor, 801), "Wake test")
        button(editor, 1)
        wait_for((data / "devices.dat").exists)
    with viewer(folder, keep_center=True) as win:
        assert user.IsWindowVisible(user.GetDlgItem(win, 200))
        # The reserved port rejects connects. The row exposes Wake without moving Connect.
        def wake_row():
            click(win, 535, 216)
            return not user.IsWindowEnabled(win)
        wait_for(wake_row)
        mac = "02:01:02:03:04:05"
        entry = owned_dialog(win, 402)
        assert send(entry, 0x400, 0, 0) & 0xffff == 2
        assert target in value_of(user.GetDlgItem(entry, 403))
        assert not value_of(user.GetDlgItem(entry, 402))
        fill(user.GetDlgItem(entry, 402), mac)
        send(entry, 6, 0, 0)  # Switching apps retains the typed address, but cannot confirm.
        assert user.IsWindow(entry) and value_of(user.GetDlgItem(entry, 402)) == mac
        button(entry, 1)
        assert not capture.exists()
        send(entry, 6, 1, 0)
        button(entry, 2)
        assert not capture.exists()
        menu_items(win, "device_more", select=5)
        panel = owned_dialog(win, 402)
        assert not value_of(user.GetDlgItem(panel, 402)), "A one-off address was stored"
        fill(user.GetDlgItem(panel, 402), "01:02:03:04:05:06")
        button(panel, 1)
        assert user.IsWindow(panel) and not capture.exists()
        fill(user.GetDlgItem(panel, 402), mac.replace(":", ""))
        snapshot(panel, "wake-confirm")
        since = time.monotonic()
        button(panel, 1)
        assert value_of(user.GetDlgItem(panel, 402)) == mac
        again = user.GetDlgItem(panel, 1)
        status = user.GetDlgItem(panel, 401)
        expected = b"\xff" * 6 + bytes.fromhex(mac.replace(":", "")) * 16
        assert capture.read_bytes() == expected
        assert "30" in value_of(status) and not user.IsWindowEnabled(again)
        snapshot(panel, "wake-requested")
        # The loopback socket is bound but not listening. A request is not a receipt.
        while not user.IsWindowEnabled(again) and time.monotonic() - since < 36:
            time.sleep(0.1)
        assert 30 <= time.monotonic() - since < 36 and user.IsWindowEnabled(again)
        assert "30" in value_of(status)
        snapshot(panel, "wake-timeout")
        server.listen(1)
        button(panel, 1)
        peer, _ = server.accept()
        with peer:
            peer.settimeout(3)
            assert not peer.recv(1), "The probe must not send login data"
        wait_for(lambda: user.IsWindowEnabled(again))
        assert "端口可达" in value_of(status) or "Reachable" in value_of(status)
        assert "再次睡眠" in value_of(status) or "sleep again" in value_of(status)
        assert user.IsWindowVisible(user.GetDlgItem(panel, 407))
        button(panel, 407)
        snapshot(panel, "wake-reachable")
        assert capture.read_bytes() == expected, "Check again must not send another request"
        button(panel, 1)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 101)))
        assert value_of(user.GetDlgItem(win, 101)) == target
        assert not value_of(user.GetDlgItem(win, 103))
        assert not (data / "history.txt").exists()


if __name__ == "__main__":
    program = Path(sys.argv[1])
    marker = "wake-capture.bin".encode("utf-16le")
    if program.name.lower() != "clipboard_fixture.exe" or marker not in program.read_bytes():
        raise RuntimeError("Requires the offline wake fixture")
    with tempfile.TemporaryDirectory() as root:
        cache(root)
    with tempfile.TemporaryDirectory() as root, socket.socket() as server:
        server.bind(("127.0.0.1", 0))
        server.settimeout(5)
        exercise(root, server)
