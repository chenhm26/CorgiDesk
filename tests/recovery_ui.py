"""Pause a real viewer with a pending paste. Use only the test clipboard."""
from contextlib import closing
from pathlib import Path
from struct import pack
import sys
import tempfile
import time

from apple_desktop import pushing
from apple_peer import COMMANDS, FRAME, archive, message, reply, request
from loopback import listener, read, rect, secure_desktop, update
from paste_ui import control
from ui_smoke import (fill, find_viewer, home_click, key, quiet_environment, send, user,
                      wait_for, wait_for_desktop)
from ui_viewer import launch_viewer


def expect_message(peer, step, expected):
    def describe(event):
        if event[0] == "send":
            return f"send({len(event[1])} bytes)"
        return str(event)

    actual = message(peer)
    assert actual == expected, f"{step}: expected {describe(expected)}, received {describe(actual)}"


def exercise(proc, server):
    window = wait_for(lambda: find_viewer(proc.pid))
    field = lambda i: user.GetDlgItem(window, i)
    wait_for(lambda: field(101))
    time.sleep(0.12)
    home_click(window, "clipboard")
    fill(field(101), "127.0.0.1:" + str(server.getsockname()[1]))
    fill(field(102), "desktop")
    fill(field(103), "test")
    send(window, 0x111, 1, 0)
    accepts_files = lambda: user.GetWindowLongW(window, -20) & 0x10
    with closing(server.accept()[0]) as sock:
        peer = secure_desktop(sock, "mac", 16, 16, commands=COMMANDS | {9, 34}, clipboard=True)
        sock.settimeout(9)
        peer.send_record(FRAME)
        assert read(peer, 16) == pushing(16, 16)
        wait_for_desktop(window)
        wait_for(accepts_files)
        key(window, 0x75)
        sample = "delayed paste"
        peer.send_record(reply(request(peer), sample))
        wait_for(lambda: user.GetPropW(window, "CorgiDeskTestCopied"))
        control(window, "V")
        expect_message(peer, "Ctrl+V 1/4", ("key", 1, 0xffeb))
        expect_message(peer, "Ctrl+V 2/4", ("send", archive(sample)))
        token = request(peer)
        expect_message(peer, "Ctrl+V 4/4", ("key", 0, 0xffeb))
        assert read(peer, 10) == pack(">BB4H", 3, 0, 0, 0, 1, 1)
        wait_for(lambda: not accepts_files())
        key(window, ord("X"))
        key(window, 0x75)
        peer.send_record(reply(token, sample))
        assert read(peer, 10) == pack(">BB4H", 3, 0, 0, 0, 16, 16)
        peer.send_record(update(rect(0, 0, 1, 1, 0, bytes(4))))
        time.sleep(0.25)
        assert not accepts_files()
        control(window, "V")
        peer.send_record(FRAME)
        wait_for(accepts_files)
        key(window, 0x25)
        expect_message(peer, "after recovery 1/2", ("key", 1, 0xff51))
        expect_message(peer, "after recovery 2/2", ("key", 0, 0xff51))
    wait_for(lambda: user.IsWindowVisible(field(101)) and user.IsWindowEnabled(field(103)))
    assert send(field(103), 0x0e, 0, 0) == 0
    send(window, 0x10, 0, 0)
    assert proc.wait(timeout=5) == 0


if __name__ == "__main__":
    if Path(sys.argv[1]).name.lower() != "clipboard_fixture.exe":
        raise RuntimeError("This test requires the memory clipboard fixture")
    with closing(listener()) as server, tempfile.TemporaryDirectory() as folder:
        proc = launch_viewer(sys.argv[1], quiet_environment(folder))
        try:
            exercise(proc, server)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
