"""Opt into high performance, verify the real Windows renderer and return home."""
from contextlib import closing
import socket
import sys
import tempfile
import time

from ui_viewer import launch_viewer
from apple_media import exercise
from ui_smoke import (fill, find_viewer, home_click, menu_items, quiet_environment, send, size,
                      snapshot, user, wait_for, wait_for_desktop)


def check(proc, server):
    window = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(window, 101))
    time.sleep(.15)
    home_click(window, "performance")
    time.sleep(0.1)
    snapshot(window, "media-home")
    fill(user.GetDlgItem(window, 101), "127.0.0.2:" + str(server.getsockname()[1]))
    fill(user.GetDlgItem(window, 102), "fixture")
    fill(user.GetDlgItem(window, 103), "test")
    send(window, 0x111, 1, 0)

    def displayed():
        wait_for_desktop(window)
        time.sleep(1.2)
        w, h = size(window)
        b, g, r = snapshot(window, "media-viewer")(w // 2, h // 2)
        assert r > 200 and b < 40 and g < 40, (b, g, r)
        assert {8, 9}.isdisjoint(menu_items(window, "mac"))

    with closing(server.accept()[0]) as peer:
        exercise(peer, "media", displayed)
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 101)))
    send(window, 0x10, 0, 0)
    assert proc.wait(timeout=4) == 0


def release_profile(profile):
    # The browser subprocess may still own EBWebView/lockfile after the host exits.
    try:
        profile.cleanup()
    except PermissionError:
        return False
    return True


if __name__ == "__main__":
    profile = tempfile.TemporaryDirectory()
    with closing(socket.socket()) as server:
        server.bind(("127.0.0.2", 0))
        server.listen(1)
        server.settimeout(8)
        proc = launch_viewer(sys.argv[1], quiet_environment(profile.name), activate=True)
        try:
            check(proc, server)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
            wait_for(lambda: release_profile(profile))
