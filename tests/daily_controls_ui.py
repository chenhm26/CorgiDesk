"""First use, saved accounts and explicit IME choices on an isolated Windows desktop."""
from contextlib import closing, contextmanager
from pathlib import Path
import tempfile

from device_states_ui import checks
from devices_ui import button, click
from history_ui import endpoint, submit_login, viewer
from loopback import listener
from shortcuts_ui import active_desktop
from ui_smoke import (fill, mac_list_visible, menu_items, owned_dialog, paint_controls, restore_sharing, send, snapshot, user, value_of,
                      wait_for, wait_for_desktop, wait_for_keyboard)


def save(win, server, name, account=""):
    fill(user.GetDlgItem(win, 101), endpoint(server))
    fill(user.GetDlgItem(win, 102), account)
    click(win, 350, 434)
    editor = owned_dialog(win, 801)
    fill(user.GetDlgItem(editor, 801), name)
    if account:
        button(editor, 805)
    button(editor, 1)
    wait_for(lambda: not user.IsWindow(editor))


@contextmanager
def desktop(win, server, changed=False):
    assert value_of(user.GetDlgItem(win, 101)) == endpoint(server)
    fill(user.GetDlgItem(win, 102), "desktop")
    fill(user.GetDlgItem(win, 103), "test")
    submit_login(win, server, changed)
    with active_desktop(server):
        wait_for_desktop(win)
        wait_for_keyboard(win)
        yield
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 103)))


def input_choice(folder, one, two):
    path = Path(folder) / "CorgiDesk" / "devices.dat.ime"
    with viewer(folder, activate=True) as win:
        wait_for_keyboard(user.GetDlgItem(win, 101))
        snapshot(win, "daily-first")
        click(win, 328, 232)
        snapshot(win, "daily-username")
        click(win, 328, 232)
        save(win, one, "No account")
        wait_for(lambda: mac_list_visible(win))
        wait_for_keyboard(user.GetDlgItem(win, 102))
        with desktop(win, one):
            menu_items(win, "ime", select=8)
            assert not path.exists(), "An account must never be saved by selecting the IME"
    with viewer(folder) as win:
        assert checks((one, two), 1) == {one}
        save(win, two, "书房 Mac mini", "desktop")
        wait_for(lambda: mac_list_visible(win))
        wait_for_keyboard(user.GetDlgItem(win, 103))
        with desktop(win, two, changed=True):
            assert 9 in menu_items(win, "ime", checked=True)
            menu_items(win, "ime", select=8)
            wait_for(path.exists)
            for text in ("desktop", endpoint(two), "test"):
                assert text.encode("utf-16le") not in path.read_bytes()
    with viewer(folder, keep_home=True) as win:
        assert checks((one, two), 2) == {one, two}
        assert value_of(user.GetDlgItem(win, 101)) == endpoint(two)
        assert value_of(user.GetDlgItem(win, 102)) == "desktop"
        wait_for_keyboard(user.GetDlgItem(win, 103))
        snapshot(win, "daily-saved")
        search = user.GetDlgItem(win, 199)
        assert user.IsWindowVisible(search)
        fill(search, "No account")
        wait_for(lambda: not user.IsWindowVisible(user.GetDlgItem(win, 101)))
        send(win, 0x111, 1, 0)  # A filtered-out selection must not connect on Enter.
        assert value_of(user.GetDlgItem(win, 101)) == endpoint(two)
        fill(search, "no such device")
        snapshot(win, "daily-empty")
        fill(search, "")
        wait_for(lambda: mac_list_visible(win))
        assert value_of(user.GetDlgItem(win, 101)) == endpoint(two)
        paint_controls(win)
        fill(user.GetDlgItem(win, 103), "temporary")
        click(win, 736, 140)
        with closing(two.accept()[0]) as checking:
            checking.settimeout(2)
            click(win, 100, 227)
            assert not checking.recv(1), "Switching devices must close the previous check without sending anything"
        assert value_of(user.GetDlgItem(win, 101)) == endpoint(one)
        assert not value_of(user.GetDlgItem(win, 102))
        wait_for_keyboard(user.GetDlgItem(win, 102))
        assert not send(user.GetDlgItem(win, 103), 0x0e, 0, 0)
        click(win, 277, 434)
        wait_for(lambda: not mac_list_visible(win))
        wait_for_keyboard(user.GetDlgItem(win, 101))
        assert not value_of(user.GetDlgItem(win, 101))
    for mode, select in ((8, 9), (9, 10), (9, 0)):
        with viewer(folder) as win:
            fill(user.GetDlgItem(win, 101), endpoint(two))
            with desktop(win, two):
                assert mode in menu_items(win, "ime", checked=True)
                if select == 10:
                    restore_sharing(win)
                if select:
                    menu_items(win, "ime", select=select)
                    assert select in menu_items(win, "ime", checked=True)
                assert not path.exists(), "Paste authorization must never become a saved input mode"


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp, closing(listener()) as first, closing(listener()) as second:
        input_choice(temp, first, second)
    print("Saved ordinary IME is scoped to an existing device and account across process restarts")
