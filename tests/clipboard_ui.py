"""Check per-session consent without reading or writing any clipboard."""
from contextlib import closing
from pathlib import Path
import sys
import tempfile
import time

from ui_viewer import launch_viewer
from apple_peer import COMMANDS, message, reply, request
from loopback import listener, secure_desktop
from ui_smoke import (desktop, fill, find_viewer, home_click, key, open_settings, quiet_environment, restore_sharing,
                      send, snapshot, user, value_of, wait_for, wait_for_desktop, WM_KEYDOWN, WM_KEYUP)


def confirm_off(window, peer):
    key(window, 0x75)  # F6 goes to the Mac instead of fetching clipboard contents.
    assert [message(peer), message(peer)] == [("key", 1, 0xffc3), ("key", 0, 0xffc3)]


def connect(proc, server, commands, disable=False, manual=False):
    available = 31 in commands
    enabled = available and not disable
    window = wait_for(lambda: find_viewer(proc.pid))
    field = lambda index: user.GetDlgItem(window, index)
    wait_for(lambda: field(101))
    time.sleep(0.12)
    if not disable:
        home_click(window, "clipboard")
        if manual:
            home_click(window, "shared_keys")
            snapshot(window, "manual-sharing")
    fill(field(101), "127.0.0.1:" + str(server.getsockname()[1]))
    fill(field(102), "desktop")
    fill(field(103), "test")
    send(window, 0x111, 1, 0)
    with closing(server.accept()[0]) as peer:
        peer = secure_desktop(peer, "mac", 3840, 2160, commands=commands, clipboard=True)
        peer.sendall(desktop())
        wait_for_desktop(window)
        time.sleep(0.18)
        dialog = open_settings(window)
        item = lambda index: user.GetDlgItem(dialog, index)
        assert not any(item(i) for i in (201, 202, 203, 204, 209))
        assert bool(send(item(211), 0xf0, 0, 0)) == enabled
        assert bool(user.IsWindowEnabled(item(211))) == available
        assert bool(user.IsWindowEnabled(item(205))) == enabled
        assert value_of(item(212))
        if available and not enabled:
            send(item(211), 0xf5, 0, 0)
            assert user.IsWindowEnabled(item(205))
            send(item(2), 0xf5, 0, 0)  # Cancel must leave sharing off.
            wait_for(lambda: not user.IsWindow(dialog))
            confirm_off(window, peer)
            dialog = open_settings(window)
            assert not send(item(211), 0xf0, 0, 0)
            send(item(211), 0xf5, 0, 0)
            assert user.IsWindowEnabled(item(205))
        if available:
            assert bool(send(item(205), 0xf0, 0, 0)) == (not manual)
            if manual:
                send(item(205), 0xf5, 0, 0)  # Explicitly enable the shortcut for the later copy.
            time.sleep(0.5)
            snapshot(dialog, "clipboard-native")
        send(item(1), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))
        if available:
            key(window, 0x79)  # read-only
            dialog = open_settings(window)
            assert not user.IsWindowEnabled(item(211)) and not send(item(211), 0xf0, 0, 0)
            send(item(2), 0xf5, 0, 0)
            wait_for(lambda: not user.IsWindow(dialog))
            key(window, 0x75)
            key(window, 0x76)
            key(window, 0x79)
            confirm_off(window, peer)
            restore_sharing(window)
            send(window, WM_KEYDOWN, 0x11, 1)
            key(window, ord("C"))
            send(window, WM_KEYUP, 0x11, 1)
            events = [message(peer) for _ in range(4)]
            assert events == [
                ("key", 1, 0xffeb), ("key", 1, ord("c")),
                ("key", 0, ord("c")), ("key", 0, 0xffeb)], events
            peer.sendall(reply(request(peer), ""))  # Empty replies never write the OS clipboard.
            time.sleep(0.15)
            key(window, 0x75)
            peer.sendall(reply(request(peer), ""))
            if disable:
                dialog = open_settings(window)
                assert send(item(211), 0xf0, 0, 0)
                send(item(211), 0xf5, 0, 0)
                send(item(1), 0xf5, 0, 0)
                wait_for(lambda: not user.IsWindow(dialog))
                confirm_off(window, peer)
    wait_for(lambda: user.IsWindowVisible(field(101)))
    if not disable:
        # A second connection in the same window must require fresh consent.
        fill(field(103), "test")
        send(window, 0x111, 1, 0)
        with closing(server.accept()[0]) as peer:
            channel = secure_desktop(peer, "mac", 3840, 2160, commands=COMMANDS, clipboard=True)
            channel.sendall(desktop())
            wait_for_desktop(window)
            confirm_off(window, channel)
            dialog = open_settings(window)
            assert user.IsWindowEnabled(item(211)) and not send(item(211), 0xf0, 0, 0)
            send(item(2), 0xf5, 0, 0)
            wait_for(lambda: not user.IsWindow(dialog))
        wait_for(lambda: user.IsWindowVisible(field(101)))
    send(window, 0x10, 0, 0)
    assert proc.wait(timeout=4) == 0


if __name__ == "__main__":
    with closing(listener()) as server, tempfile.TemporaryDirectory() as parent:
        def run(*args, **kwargs):
            proc = launch_viewer(sys.argv[1], quiet_environment(parent))
            try:
                connect(proc, server, *args, **kwargs)
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()

        run(COMMANDS)
        run(COMMANDS, manual=True)
        run(COMMANDS - {31})
        run(COMMANDS, disable=True)
        assert not (Path(parent) / "CorgiDesk" / "clipboard.ini").exists()
        assert not (Path(parent) / "FrameFit").exists()
    print("Native clipboard availability, shortcuts and per-session opt-in passed")
