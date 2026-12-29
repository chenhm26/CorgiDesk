"""Only visible saved endpoints may receive an empty, one-shot TCP check."""
from contextlib import closing, ExitStack
import select
import sys
import tempfile
import time

from devices_ui import button, click
from history_ui import endpoint, viewer
from loopback import listener
from ui_smoke import fill, home_click, key, login_options, menu_items, owned_dialog, snapshot, user, wait_for


def no_checks(servers, timeout=0.55):
    assert not select.select(servers, [], [], timeout)[0], "unexpected additional connection"


def checks(servers, count):
    seen = set()
    for _ in range(count):
        ready = select.select(servers, [], [], 2)[0]
        assert ready, f"only saw {len(seen)} of {count} port checks"
        assert ready[0] not in seen, "duplicate check"
        seen.add(ready[0])
        with closing(ready[0].accept()[0]) as client:
            client.settimeout(1)
            assert client.recv(1) == b"", "a status check sent user data"
    no_checks(servers)
    return seen


def save(win, server, index):
    login_options(win)
    fill(user.GetDlgItem(win, 101), endpoint(server))
    click(win, 350, 434)
    editor = owned_dialog(win, 801)
    fill(user.GetDlgItem(editor, 801), f"Studio {index}")
    if not index:
        button(editor, 806)
    button(editor, 1)
    wait_for(lambda: not user.IsWindow(editor))


def exercise(folder, servers):
    with viewer(folder) as win:
        for index, server in enumerate(servers):
            save(win, server, index)
        no_checks(servers)
    with viewer(folder, keep_home=True) as win:
        first = checks(servers, 4)
        snapshot(win, "my-macs-status")
        home_click(win, "refresh_macs")
        assert checks(servers, 4) == first
        home_click(win, "devices")
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 200)))
        assert checks(servers, 4) == first
        snapshot(win, "device-status")
        expected = menu_items(win, "device_more")
        assert {1, 4, 5} <= expected
        assert menu_items(win, "device_context") == expected
        key(win, 0x28)
        assert menu_items(win, "device_key") == expected
        no_checks(servers)
        click(win, 190, 156)  # Already selected.
        search = user.GetDlgItem(win, 200)
        fill(search, "no match")
        fill(search, "")
        no_checks(servers)
        click(win, 596, 512)
        last = checks(servers, 1)
        assert not last & first and last | first == set(servers)
        click(win, 499, 107)
        click(win, 499, 107)  # Ignore duplicate clicks while checking.
        assert checks(servers, 1) == last
        click(win, 486, 512)
        assert checks(servers, 4) == first
        click(win, 75, 156)
        assert checks(servers, 1) == {servers[0]}
        click(win, 315, 156)  # Empty history.
        no_checks(servers)
        click(win, 190, 156)
        assert checks(servers, 4) == first
        for _ in range(4):
            key(win, 0x28)
        assert checks(servers, 1) == last
        key(win, 0x26)
        assert checks(servers, 4) == first
        time.sleep(1)
        no_checks(servers)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as root, ExitStack() as stack:
        exercise(root, [stack.enter_context(closing(listener())) for _ in range(5)])
    print("Startup, manual checks, pagination, keyboard, filtering, no polling and no authentication passed")
