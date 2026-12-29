"""Exercise local key preview and saved device bindings across process restarts."""
from contextlib import closing, contextmanager
from pathlib import Path
import tempfile

from apple_peer import message
from devices_ui import button, click
from history_ui import endpoint, submit_login, viewer
from loopback import listener
from shortcuts_ui import active_desktop
from ui_smoke import (fill, key, owned_dialog, send, side_row, snapshot, user,
                      value_of, wait_for, wait_for_desktop, wait_for_keyboard)


@contextmanager
def session(folder, server, save=False):
    with viewer(folder) as win:
        previous = value_of(user.GetDlgItem(win, 101))
        fill(user.GetDlgItem(win, 101), endpoint(server))
        if save:
            click(win, 350, 434)
            panel = owned_dialog(win, 801)
            fill(user.GetDlgItem(panel, 801), "Saved Mac")
            button(panel, 1)
            wait_for(lambda: not user.IsWindow(panel))
            assert value_of(user.GetDlgItem(win, 101)) == endpoint(server)
        # This device was saved before the user supplied an account.
        fill(user.GetDlgItem(win, 102), "desktop")
        fill(user.GetDlgItem(win, 103), "test")
        submit_login(win, server, previous and previous != endpoint(server))
        with active_desktop(server) as (peer, _):
            wait_for_desktop(win)
            wait_for_keyboard(win)
            yield win, peer
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 101)))


def panel(win):
    side_row(win, "shortcuts")
    dialog = owned_dialog(win, 1010)
    wait_for(lambda: value_of(user.GetDlgItem(dialog, 1017)))
    return dialog


def bind(dialog, control, vk):
    button(dialog, control)
    key(user.GetDlgItem(dialog, control), vk)


def check(win, peer, vk):
    key(win, vk)
    for down, sequence in [(1, [0xffeb, 0xff09]), (0, [0xff09, 0xffeb])]:
        for symbol in sequence:
            got = message(peer)
            assert got == ("key", down, symbol), got


def exercise(folder, one, two):
    path = Path(folder) / "CorgiDesk" / "shortcuts.dat"
    with session(folder, two) as (win, peer):
        d = panel(win)
        assert not user.IsWindowEnabled(user.GetDlgItem(d, 1032))
        bind(d, 1010, 0x71)  # F2 switches apps for the PC.
        bind(d, 1033, 0x71)
        assert "Command + Tab" in value_of(user.GetDlgItem(d, 405))
        snapshot(d, "shortcut-preview")
        assert not path.exists()
        button(d, 1)
        check(win, peer, 0x71)  # Preview must not have sent anything.
    with session(folder, one, save=True) as (win, peer):
        check(win, peer, 0x71)
        d = panel(win)
        assert user.IsWindowEnabled(user.GetDlgItem(d, 1032))
        button(d, 1032)
        bind(d, 1010, 0x72)
        button(d, 1)
        check(win, peer, 0x72)
        for value in (endpoint(one), "desktop", "test"):
            assert value.encode("utf-16le") not in path.read_bytes()
    with session(folder, two) as (win, peer):
        check(win, peer, 0x71)
    with session(folder, one) as (win, peer):
        check(win, peer, 0x72)
        d = panel(win)
        assert send(user.GetDlgItem(d, 1032), 0xf0, 0, 0) == 1
        button(d, 1032)
        assert value_of(user.GetDlgItem(d, 1010)) == "F2"
        button(d, 2)
        check(win, peer, 0x72)
        d = panel(win)
        button(d, 1032)
        button(d, 1)
        check(win, peer, 0x71)
        d = panel(win)
        button(d, 1030)
        button(d, 1)
        wait_for(lambda: not path.exists())


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp, closing(listener()) as first, closing(listener()) as second:
        exercise(temp, first, second)
    print("Local preview, PC defaults and device overrides survived restart and reset")
