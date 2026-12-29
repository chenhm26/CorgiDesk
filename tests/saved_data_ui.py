"""Cross-window checks for separate device and recent-connection preferences."""
from contextlib import closing, ExitStack
from pathlib import Path
import sys
import tempfile

from devices_ui import button, click, open_devices
from history_ui import accept_login, endpoint, login, records, reserved, viewer
from loopback import listener, secure_desktop
from tabs_ui import accept, tap, visible
from ui_smoke import (desktop, fill, find_viewer, home_click, key, mac_list_visible, owned_dialog, quiet_environment,
                      send, snapshot, user, value_of, wait_for, wait_for_desktop)
from ui_viewer import launch_viewer


def remember_login(folder, server):
    with viewer(folder) as window:
        fill(user.GetDlgItem(window, 101), endpoint(server))
        fill(user.GetDlgItem(window, 102), "alice")
        home_click(window, "save_address")
        home_click(window, "save_username")
        login(window, server)
    path = Path(folder) / "CorgiDesk" / "history.txt"
    assert records(path) == [endpoint(server) + "\talice"]
    return path


def save_device(window, save_account):
    click(window, 350, 434)
    editor = owned_dialog(window, 801)
    fill(user.GetDlgItem(editor, 801), "Studio")
    if save_account:
        button(editor, 805)
    button(editor, 1)
    wait_for(lambda: not user.IsWindow(editor))


def favorite_after_edit(folder, target):
    with viewer(folder) as window:
        fill(user.GetDlgItem(window, 101), target)
        fill(user.GetDlgItem(window, 102), "alice")
        save_device(window, True)
    with viewer(folder, keep_center=True) as stale:
        with viewer(folder, keep_center=True) as other:
            click(other, 700, 216)
            editor = owned_dialog(other, 801)
            fill(user.GetDlgItem(editor, 801), "Updated")
            button(editor, 805)  # Stop saving the username.
            button(editor, 807)  # Enable view only.
            button(editor, 1)
        click(stale, 56, 216)
    with viewer(folder, keep_center=True) as window:
        click(window, 700, 216)
        editor = owned_dialog(window, 801)
        assert send(user.GetDlgItem(editor, 806), 0xf0, 0, 0), "Favorite was not saved"
        assert send(user.GetDlgItem(editor, 807), 0xf0, 0, 0), "Starring restored control access"
        assert not value_of(user.GetDlgItem(editor, 804)), "Starring restored a forgotten username"
        assert value_of(user.GetDlgItem(editor, 801)) == "Updated"
        button(editor, 2)


def device_without_account(folder, server):
    path = remember_login(folder, server)
    with viewer(folder) as window:
        save_device(window, False)
    with viewer(folder, keep_center=True) as window:
        click(window, 634, 216)
        account = user.GetDlgItem(window, 102)
        assert not value_of(account)
        fill(account, "alice")
        login(window, server)
        assert records(path) == [endpoint(server) + "\talice"], "Device login erased a recent username"
        fill(account, "bob")
        login(window, server)
        assert records(path) == [endpoint(server) + "\talice"], "An unchecked account replaced the saved one"
        home_click(window, "save_username")
        login(window, server)
        assert records(path) == [endpoint(server) + "\tbob"], "Explicit account opt-in must still work"
    with viewer(folder, keep_center=True) as window:
        click(window, 315, 156)
        send(window, 0x100, 0x28, 1)
        user.PostMessageW(window, 0x100, 0x2e, 1)
        wait_for(lambda: not path.exists())
        assert (path.parent / "devices.dat").exists(), "Delete in Recents must not forget a device"


def revoked_in_other_process(folder, server):
    path = remember_login(folder, server)
    with viewer(folder) as first:
        with viewer(folder) as other:
            home_click(other, "save_username")
            assert records(path) == [endpoint(server)]
        open_devices(first)
        key(first, 0x1b)
        login(first, server)
        assert records(path) == [endpoint(server)], "A form refresh restored a forgotten username"
        home_click(first, "save_username")
        login(first, server)
        assert records(path) == [endpoint(server) + "\talice"]


def revoked_during_login(folder, server):
    path = remember_login(folder, server)
    with viewer(folder) as first, viewer(folder) as other:
        password = user.GetDlgItem(first, 103)
        fill(password, "fixture-secret")
        send(first, 0x111, 1, 0)
        with closing(accept_login(server)) as peer:
            home_click(other, "save_address")
            assert not path.exists()
            channel = secure_desktop(peer, "mac", 3840, 2160, username=b"alice", password=b"fixture-secret")
            channel.sendall(desktop())
            wait_for_desktop(first)
        wait_for(lambda: user.IsWindowVisible(password) and user.IsWindowEnabled(password))
        assert not path.exists(), "A pending login restored a deleted record"


def revoked_in_other_tab(folder, server):
    path = remember_login(folder, server)
    proc = launch_viewer(sys.argv[1], quiet_environment(folder), activate=True)
    try:
        first = wait_for(lambda: find_viewer(proc.pid))
        wait_for(lambda: mac_list_visible(first))
        snapshot(first, "daily-history")
        key(first, 0x7b)
        other = wait_for(lambda: visible(proc.pid, first))
        fill(wait_for(lambda: user.GetDlgItem(other, 101)), endpoint(server))
        assert value_of(user.GetDlgItem(other, 102)) == "alice"
        tap(other, 40, 399 + 44)
        wait_for(lambda: not path.exists())
        tap(other, 85)
        wait_for(lambda: user.IsWindowVisible(first))
        key(first, 0x1b)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(first, 101)))
        login(first, server)
        assert not path.exists(), "Returning to the original tab restored a deleted record"
        tap(first, 40, 399 + 44)
        login(first, server)
        assert records(path) == [endpoint(server)], "Re-enabling address history must not restore the account"
        user.PostMessageW(first, 0x10, 0, 0)
        accept(first, True)
        assert proc.wait(timeout=5) == 0
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder, ExitStack() as stack:
        favorite_after_edit(folder, reserved(stack))
    for scenario in (device_without_account, revoked_in_other_process, revoked_in_other_tab, revoked_during_login):
        with tempfile.TemporaryDirectory() as folder, closing(listener()) as server:
            scenario(folder, server)
