"""Use an isolated device book and the loopback viewer. Never inspect other credentials."""
from contextlib import closing, contextmanager
from pathlib import Path
import select
import tempfile

from devices_ui import button, click
from history_ui import accept_login, endpoint, submit_login, viewer
from loopback import listener, secure_desktop
from ui_smoke import (desktop, fill, mac_list_visible, menu_items, owned_dialog, paint_controls,
                      send, snapshot, user, value_of, wait_for)


@contextmanager
def saved_home(folder):
    with viewer(folder, keep_home=True) as win:
        wait_for(lambda: mac_list_visible(win))
        paint_controls(win)
        yield win


def confirm(win, server, x, y, accept=True):
    click(win, x, y)
    consent(win, server, accept)


def consent(win, server, accept=True):
    dialog = owned_dialog(win, 402)
    text = value_of(user.GetDlgItem(dialog, 402))
    assert endpoint(server) in text and "desktop" in text
    assert "fixture-secret" not in text
    assert "Windows 凭据管理器" in text and "共用" in text
    snapshot(dialog, "remember-consent")
    button(dialog, 1 if accept else 2)
    wait_for(lambda: user.IsWindowEnabled(win))


def editor_opt_in(folder, server):
    with viewer(folder) as win:
        fill(user.GetDlgItem(win, 101), endpoint(server))
        fill(user.GetDlgItem(win, 102), "desktop")
        fill(user.GetDlgItem(win, 103), "fixture-secret")
        click(win, 350, 434)
        editor = owned_dialog(win, 801)
        fill(user.GetDlgItem(editor, 801), "书房 Mac mini")
        assert not send(user.GetDlgItem(editor, 819), 0xf0, 0, 0)
        button(editor, 819)
        assert send(user.GetDlgItem(editor, 805), 0xf0, 0, 0)
        snapshot(editor, "remember-editor")
        button(editor, 1)
        consent(win, server)
        assert send(user.GetDlgItem(win, 103), 0x0e, 0, 0) == len("fixture-secret")
        enter(win, server, b"fixture-secret")
    with saved_home(folder) as win:
        assert not user.IsWindowVisible(user.GetDlgItem(win, 103))
        snapshot(win, "remember-device")
        menu_items(win, "settings", select=502)
        paint_controls(win)
        snapshot(win, "remember-device-light")
        menu_items(win, "language", select=510)
        paint_controls(win)
        snapshot(win, "remember-device-en")
        assert not user.IsWindowVisible(user.GetDlgItem(win, 103))
        click(win, 753, 340)
        button(owned_dialog(win, 501), 6)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 103)))
        assert not (Path(folder) / "CorgiDesk" / "devices.dat.logins").exists()


def enter(win, server, secret):
    submit_login(win, server)
    with closing(accept_login(server)) as peer:
        link = secure_desktop(peer, "mac", 3840, 2160, username=b"desktop", password=secret)
        link.sendall(desktop())
        wait_for(lambda: not user.IsWindowVisible(user.GetDlgItem(win, 101)))
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 101)))


def exercise(folder, server):
    path = Path(folder) / "CorgiDesk" / "devices.dat.logins"
    with viewer(folder, keep_home=True) as win:
        fill(user.GetDlgItem(win, 101), endpoint(server))
        fill(user.GetDlgItem(win, 102), "desktop")
        fill(user.GetDlgItem(win, 103), "fixture-secret")
        confirm(win, server, 59, 434, False)
        assert not path.exists()
        confirm(win, server, 59, 434)
        snapshot(win, "remember-first")
        submit_login(win, server)
        with closing(accept_login(server)) as peer:
            # Even after a successful login, cancellation before a frame must not save.
            secure_desktop(peer, "mac", 3840, 2160, username=b"desktop", password=b"fixture-secret")
            send(win, 0x111, 1, 0)
        wait_for(lambda: user.IsWindowEnabled(user.GetDlgItem(win, 103)))
    with saved_home(folder) as win:
        password = user.GetDlgItem(win, 103)
        assert user.IsWindowVisible(password) and user.IsWindowEnabled(password)
        fill(password, "fixture-secret")
        confirm(win, server, 368, 340)
        enter(win, server, b"fixture-secret")
        for item in (path, path.parent / "devices.dat"):
            data = item.read_bytes()
            assert b"fixture-secret" not in data and "fixture-secret".encode("utf-16le") not in data
    with saved_home(folder) as win:
        password = user.GetDlgItem(win, 103)
        assert not user.IsWindowVisible(password) and not value_of(password)
        snapshot(win, "remember-saved")
        submit_login(win, server)
        with closing(accept_login(server)) as peer:
            assert secure_desktop(peer, "denied", 3840, 2160, username=b"desktop", password=b"fixture-secret") is None
        wait_for(lambda: user.IsWindowVisible(password) and user.IsWindowEnabled(password))
        assert not value_of(password) and not select.select([server], [], [], 0.3)[0]
        paint_controls(win)
        snapshot(win, "remember-denied")
    with saved_home(folder) as win:
        enter(win, server, b"fixture-secret")
        assert not select.select([server], [], [], 0.3)[0], "A dropped connection must not retry on its own"
    with saved_home(folder) as win:
        password = user.GetDlgItem(win, 103)
        click(win, 738, 291)
        assert user.IsWindowVisible(password) and not value_of(password)
        fill(password, "once-only")
        enter(win, server, b"once-only")
    with saved_home(folder) as win:
        enter(win, server, b"fixture-secret")
    with saved_home(folder) as win:
        click(win, 738, 291)
        fill(user.GetDlgItem(win, 103), "replacement")
        confirm(win, server, 368, 340)
        enter(win, server, b"replacement")
    with saved_home(folder) as win:
        enter(win, server, b"replacement")
    with saved_home(folder) as win:
        password = user.GetDlgItem(win, 103)
        fill(user.GetDlgItem(win, 102), "different")
        assert user.IsWindowVisible(password) and not value_of(password)
        fill(user.GetDlgItem(win, 102), "desktop")
        assert user.IsWindowVisible(password)
        paint_controls(win)
        click(win, 96, 190)
        assert not user.IsWindowVisible(password)
        click(win, 753, 340)
        dialog = owned_dialog(win, 501)
        assert endpoint(server) in value_of(user.GetDlgItem(dialog, 501))
        button(dialog, 6)
        wait_for(lambda: not path.exists())
        assert user.IsWindowVisible(password) and not value_of(password)
    with saved_home(folder) as win:
        assert value_of(user.GetDlgItem(win, 102)) == "desktop"
        assert user.IsWindowVisible(user.GetDlgItem(win, 103))


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder, closing(listener()) as server:
        exercise(folder, server)
    with tempfile.TemporaryDirectory() as folder, closing(listener()) as server:
        editor_opt_in(folder, server)
    print("Explicit local password storage, cancellation, one-shot override and removal passed")
