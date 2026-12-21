"""A saved profile can fill the form. A matching live tab needs no second login."""
from contextlib import closing
from pathlib import Path
import sys
import tempfile
import time

from devices_ui import button, click
from device_states_ui import no_checks
from history_ui import endpoint, viewer
from loopback import listener
from tabs_ui import form, start, visible
from ui_smoke import (fill, find_viewer, home_click, key, mouse, owned_dialog, toolbar_point, quiet_environment, send, snapshot,
                      user, value_of, wait_for)
from ui_viewer import launch_viewer


def review(window):
    click(window, 231, 154)
    panel = owned_dialog(window, 402)
    details = value_of(user.GetDlgItem(panel, 402))
    button(panel, 2)
    return details


def preferences(folder, server):
    with viewer(folder) as win:
        address, account, password = (user.GetDlgItem(win, i) for i in (101, 102, 103))
        fill(address, "studio.local")
        assert "studio.local:5900" in review(win)
        fill(address, "studio.local:5901")
        assert "studio.local:5901" in review(win)
        form(win, server)
        home_click(win, "performance")
        home_click(win, "bandwidth")
        home_click(win, "read_only")
        click(win, 350, 434)
        edit = owned_dialog(win, 801)
        fill(user.GetDlgItem(edit, 801), "Design studio")
        button(edit, 805)
        button(edit, 1)
        wait_for(lambda: not user.IsWindow(edit))
        fill(address, "other.local")
        assert not value_of(account) and not send(password, 0x0e, 0, 0)
        details = review(win)
        assert "标准模式 · 均衡" in details or "Standard · Balanced" in details, details
        fill(address, endpoint(server))
        assert value_of(account) == "desktop"
        snapshot(win, "saved-profile")
        details = review(win)
        assert "高性能 · 省流量" in details or "High Performance · Low bandwidth" in details
        assert "只读" in details or "View only" in details
        assert not (Path(folder) / "CorgiDesk" / "history.txt").exists()
        no_checks([server])


def reuse(folder, server):
    proc = launch_viewer(sys.argv[1], quiet_environment(folder), activate=True)
    try:
        win = wait_for(lambda: find_viewer(proc.pid))
        wait_for(lambda: user.GetDlgItem(win, 101))
        form(win, server)
        home_click(win, "read_only")
        click(win, 350, 434)
        edit = owned_dialog(win, 801)
        fill(user.GetDlgItem(edit, 801), "Office")
        button(edit, 1)
        wait_for(lambda: not user.IsWindow(edit))
        form(win, server)
        send(win, 0x111, 1, 0)
        with closing(server.accept()[0]) as sock:
            start(win, sock)
            key(win, 0x7b)
            second = wait_for(lambda: visible(proc.pid, win))
            wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(second, 101)))
            fill(user.GetDlgItem(second, 101), endpoint(server))
            assert not value_of(user.GetDlgItem(second, 102)), "Did not opt in to save the username"
            snapshot(second, "return-session")
            user.PostMessageW(second, 0x111, 1, 0)
            wait_for(lambda: user.IsWindowVisible(win))
            no_checks([server])
            mouse(win, *toolbar_point(win, "tabbed_devices"))
            center = wait_for(lambda: visible(proc.pid, win))
            wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(center, 200)))
            no_checks([server])
            snapshot(center, "device-session")
            click(center, 635, 44 + 216)
            wait_for(lambda: user.IsWindowVisible(win))
            no_checks([server])
            mouse(win, *toolbar_point(win, "tabbed_devices"))
            wait_for(lambda: user.IsWindowVisible(center))
            wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(center, 200)))
            no_checks([server])
            click(center, 635, 44 + 216)
            wait_for(lambda: user.IsWindowVisible(win))
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 101)))
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()


if __name__ == "__main__":
    for scenario in (preferences, reuse):
        with tempfile.TemporaryDirectory() as root, closing(listener()) as server:
            scenario(root, server)
    print("Saved defaults, explicit port, active-session return without extra connections passed")
