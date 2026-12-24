"""Pre-departure service check and screen/input troubleshooting on a private listener."""
from contextlib import closing
from pathlib import Path
import select
import sys
import tempfile
import time

from apple_peer import FRAME, STATUS, message
from devices_ui import button
from history_ui import endpoint
from loopback import listener, read, secure_desktop
from ui_smoke import (fill, find_viewer, key, menu_items, owned_dialog, quiet_environment,
                      send, snapshot, user, value_of, wait_for, wait_for_desktop, wait_for_keyboard)
from ui_viewer import launch_viewer


def text(d, item):
    return value_of(user.GetDlgItem(d, item))


def checked(d, item):
    return send(user.GetDlgItem(d, item), 0xf0, 0, 0) == 1


def help_panel(win, cmd, live=False):
    menu_items(win, "session_help" if live else "help", select=cmd)
    d = owned_dialog(win, 1201 if cmd == 514 else 1211)
    wait_for(lambda: text(d, 401))
    return d


def before_login(win, server, folder):
    target = endpoint(server)
    fill(user.GetDlgItem(win, 101), target)
    fill(user.GetDlgItem(win, 102), "private-user")
    fill(user.GetDlgItem(win, 103), "private-password")
    d = help_panel(win, 514)
    assert target in text(d, 401)
    assert not select.select([server], [], [], .15)[0], "Opening the checklist should be local only"
    assert all(not checked(d, i) for i in range(1201, 1205))
    button(d, 1206)
    with closing(server.accept()[0]) as peer:
        peer.settimeout(5)
        peer.sendall(b"RFB 003.889\n")
        assert not peer.recv(1), "No credentials or RFB reply should be sent"
    wait_for(lambda: "响应" in text(d, 402) or "responded" in text(d, 402))
    assert all(not checked(d, i) for i in range(1201, 1205))
    assert "private-" not in text(d, 401) + text(d, 402) + text(d, 405)
    button(d, 1201)
    assert checked(d, 1201)
    snapshot(d, "away-service")
    button(d, 1)
    d = help_panel(win, 514)
    assert checked(d, 1201)
    button(d, 1205)
    assert not checked(d, 1201)
    button(d, 1203)
    button(d, 1206)
    with closing(server.accept()[0]) as peer:
        peer.sendall(b"RFB 003.008\n")
        assert not peer.recv(1)
    wait_for(lambda: "不兼容" in text(d, 402) or "Incompatible" in text(d, 402))
    button(d, 1)
    fill(user.GetDlgItem(win, 101), "example.invalid")
    d = help_panel(win, 514)
    assert not checked(d, 1203)
    button(d, 1)
    for name in ("history.txt", "devices.dat", "shortcuts.dat"):
        assert not (Path(folder) / "CorgiDesk" / name).exists()
    menu_items(win, "language", select=510)
    d = help_panel(win, 515)
    assert "private-" not in text(d, 402) and "Mac" in text(d, 402)
    snapshot(d, "help-offline-en")
    button(d, 1)
    assert not select.select([server], [], [], .10)[0]
    fill(user.GetDlgItem(win, 101), target)
    fill(user.GetDlgItem(win, 102), "desktop")
    fill(user.GetDlgItem(win, 103), "test")
    send(win, 0x111, 1, 0)


def live(win, server):
    with closing(server.accept()[0]) as sock:
        peer = secure_desktop(sock, "mac", 16, 16, commands={31, 33}, clipboard=True)
        peer.send_record(FRAME)
        wait_for_desktop(win)
        wait_for_keyboard(win)
        d = help_panel(win, 514, True)
        assert "16 × 16" in text(d, 402) and not checked(d, 1201)
        snapshot(d, "away-connected-en")
        button(d, 1)
        wait_for_keyboard(win)
        d = help_panel(win, 515, True)
        assert "16 × 16" in text(d, 402) and "audio" in text(d, 402).lower()
        assert endpoint(server) not in text(d, 402)
        button(d, 1213)
        # Only a full refresh may be sent. No blind mouse or keyboard input.
        while True:
            kind = read(peer, 1)[0]
            if kind == 5:
                assert read(peer, 5)[0] == 0
            elif kind == 10:
                read(peer, 3)
            else:
                assert kind == 3, kind
                if read(peer, 9)[0] == 0:
                    break
        assert "Waiting" in text(d, 401)
        assert not user.IsWindowEnabled(user.GetDlgItem(d, 1213))
        time.sleep(2)
        peer.send_record(STATUS)  # Traffic without a new desktop image.
        wait_for(lambda: "No new picture" in text(d, 401))
        assert user.IsWindowEnabled(user.GetDlgItem(d, 1213))
        snapshot(d, "help-no-picture-en")
        peer.send_record(FRAME)
        wait_for(lambda: "redrawn" in text(d, 401))
        snapshot(d, "help-redrawn-en")
        button(d, 1212)
        assert "Control" in text(d, 401)
        button(d, 1213)
        for symbol in (0xffe1, 0xffe2, 0xffe3, 0xffe4, 0xffe7, 0xffe8, 0xffe9, 0xffea, 0xffeb, 0xffec):
            assert message(peer) == ("key", 0, symbol)
        button(d, 1)
        wait_for_keyboard(win)
        key(win, 0x79)
        d = help_panel(win, 515, True)
        button(d, 1212)
        assert "View only" in text(d, 401)
        snapshot(d, "help-read-only-en")
        button(d, 1213)
        wait_for_keyboard(win)
        key(win, 0x1b)  # Leave Session settings. Control remains off.
        key(win, ord("A"))
        key(win, 0x79)
        key(win, 0x25)
        assert [message(peer), message(peer)] == [("key", 1, 0xff51), ("key", 0, 0xff51)]


if __name__ == "__main__":
    with closing(listener()) as server, tempfile.TemporaryDirectory() as folder:
        p = launch_viewer(sys.argv[1], quiet_environment(folder), activate=True)
        try:
            window = wait_for(lambda: find_viewer(p.pid))
            wait_for(lambda: user.GetDlgItem(window, 101))
            time.sleep(.15)
            before_login(window, server, folder)
            live(window, server)
        finally:
            if p.poll() is None:
                p.kill()
                p.wait()
    print("Local checklist, credential-free service test, screen refresh and input permissions passed")
