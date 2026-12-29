"""Exercise the actual bilingual device library on an isolated Windows desktop."""
from contextlib import closing, ExitStack
import ctypes as c
from ctypes import wintypes as w
from pathlib import Path
import sys
import tempfile
import time

from history_ui import clear, endpoint, login, records, reserved, viewer
from loopback import listener
from ui_smoke import (system_dark, fill, home_click, key, login_options, menu_items, owned_dialog, paint_controls, send, size, snapshot, user, value_of,
                      wait_for, WM_LBUTTONDOWN, WM_LBUTTONUP)


def click(window, x, y):
    scale = size(window)[0] / 840
    point = (round(y * scale) << 16) | round(x * scale)
    user.PostMessageW(window, WM_LBUTTONDOWN, 1, point)
    user.PostMessageW(window, WM_LBUTTONUP, 0, point)
    time.sleep(0.12)


def open_devices(window):
    home_click(window, "devices")
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 200)))
    paint_controls(window)


def button(dialog, number):
    control = user.GetDlgItem(dialog, number)
    assert control and user.IsWindowVisible(control)
    send(control, 0xf5, 0, 0)
    time.sleep(0.1)


def exercise(folder, server):
    path = Path(folder) / "CorgiDesk" / "devices.dat"
    target = endpoint(server)
    with viewer(folder) as win:
        address, account, password = [user.GetDlgItem(win, i) for i in (101, 102, 103)]
        fill(address, target)
        fill(account, "alice")
        fill(password, "fixture-secret")
        home_click(win, "read_only")
        click(win, 350, 434)
        dialog = owned_dialog(win, 801)
        assert value_of(user.GetDlgItem(dialog, 803)) == target
        assert not send(user.GetDlgItem(dialog, 805), 0xf0, 0, 0)
        fill(user.GetDlgItem(dialog, 801), "家里")
        fill(user.GetDlgItem(dialog, 802), "书房")
        button(dialog, 805)
        # A draft choice is a checkbox at the beginning of the label, not a live switch.
        favorite = user.GetDlgItem(dialog, 806)
        before = snapshot(dialog, None)
        rect = w.RECT()
        assert user.GetWindowRect(favorite, c.byref(rect))
        point = w.POINT(rect.left, rect.top)
        assert user.ScreenToClient(dialog, c.byref(point))
        button(dialog, 806)
        after = snapshot(dialog, "device-editor")
        side = rect.bottom - rect.top
        assert any(before(x, y) != after(x, y) for y in range(point.y, point.y + side)
                   for x in range(point.x, point.x + side)), "Favorite checkbox did not update"
        assert not path.exists(), "Draft settings must wait for Save"
        button(dialog, 1)
        wait_for(path.exists)
        wait_for(lambda: not user.IsWindow(dialog))
        assert send(password, 0x0e, 0, 0) == len("fixture-secret"), "Same target should keep the current draft"
        assert not (path.parent / "history.txt").exists()
        for secret in (target, "alice", "fixture-secret", "家里"):
            assert secret.encode("utf-16le") not in path.read_bytes()

    with viewer(folder, keep_center=True) as win:
        search = user.GetDlgItem(win, 200)
        assert user.IsWindowVisible(search)
        assert not user.IsWindowVisible(user.GetDlgItem(win, 103))
        snapshot(win, "devices")
        home_click(win, "language")
        assert menu_items(win, "language", checked=True) in ({509}, {510})
        key(win, 0x1b)
        menu_items(win, "settings", select=502 if system_dark() else 503)
        open_devices(win)
        snapshot(win, "devices-other")
        click(win, 75, 156)  # Favorites
        fill(search, "wrong")
        click(win, 634, 216)
        assert user.IsWindowVisible(search)
        fill(search, "书房")
        time.sleep(0.15)
        click(win, 499, 107)  # Explicit TCP check, no account or desktop sent.
        with closing(server.accept()[0]) as peer:
            peer.settimeout(2)
            assert not peer.recv(1)
        time.sleep(0.5)
        snapshot(win, "devices-checked")
        menu_items(win, "device_more", select=5)
        entry = owned_dialog(win, 402)
        fill(user.GetDlgItem(entry, 402), "ff:ff:ff:ff:ff:ff")
        button(entry, 1)
        assert user.IsWindowVisible(entry)
        assert target in value_of(user.GetDlgItem(entry, 403))
        snapshot(entry, "wake-review")
        button(entry, 2)  # Do not send a broadcast from a test.
        click(win, 634, 216)
        wait_for(lambda: not user.IsWindowVisible(search))
        assert value_of(user.GetDlgItem(win, 101)) == target
        assert value_of(user.GetDlgItem(win, 102)) == "alice"
        assert not send(user.GetDlgItem(win, 103), 0x0e, 0, 0)
        home_click(win, "save_address")
        login(win, server)
        history = path.parent / "history.txt"
        assert records(history) == [target]
        home_click(win, "recent")
        time.sleep(0.15)
        clear(win, True)
        assert path.exists() and not history.exists()
        key(win, 0x1b)
        open_devices(win)
        click(win, 700, 216)
        dialog = owned_dialog(win, 801)
        assert send(user.GetDlgItem(dialog, 807), 0xf0, 0, 0)
        fill(user.GetDlgItem(dialog, 803), "other.local")
        assert not value_of(user.GetDlgItem(dialog, 804))
        button(dialog, 2)
        assert value_of(user.GetDlgItem(win, 200)) == "书房", "Did not restore the device search"
        click(win, 56, 216)  # Unstar. The restored Favorites page should now be empty.
        click(win, 198, 156)  # The profile remains under My devices.
        click(win, 700, 216)
        dialog = owned_dialog(win, 801)
        assert not send(user.GetDlgItem(dialog, 806), 0xf0, 0, 0)
        button(dialog, 2)
        key(win, 0x28)
        user.PostMessageW(win, 0x100, 0x2e, 1)  # Delete opens a modal confirmation.
        dialog = owned_dialog(win, 501)
        assert send(dialog, 0x400, 0, 0) & 0xffff == 7
        button(dialog, 6)
        wait_for(lambda: not path.exists())
        key(win, 0x1b)
        assert not value_of(user.GetDlgItem(win, 101))
        assert not value_of(user.GetDlgItem(win, 102))

    path.write_bytes(b"damaged")
    with viewer(folder) as win:
        assert user.IsWindowVisible(user.GetDlgItem(win, 101))
        assert path.read_bytes() == b"damaged"


def example_devices(folder, stack):
    targets = [reserved(stack) for _ in range(3)]
    with viewer(folder) as win:
        for i, (target, name, group) in enumerate([
            (targets[0], "家里 Mac mini", "家庭"),
            (targets[1], "办公室", "工作"),
            (targets[2], "测试机", "工作"),
        ]):
            login_options(win)
            fill(user.GetDlgItem(win, 101), target)
            click(win, 350, 434)
            dialog = owned_dialog(win, 801)
            fill(user.GetDlgItem(dialog, 801), name)
            fill(user.GetDlgItem(dialog, 802), group)
            if not i:
                button(dialog, 806)
            button(dialog, 1)
        open_devices(win)
        search = user.GetDlgItem(win, 200)
        assert user.IsWindowVisible(search)
        def current_filter(name):
            pixel = snapshot(win, name)
            scale = size(win)[0] / 840
            selected = []
            for x in (83, 198, 315, 461):
                blue, _, red = pixel(round(x * scale), round(174 * scale))
                if blue - red > 60:
                    selected.append(x)
            return selected

        assert current_filter("devices-example") == [198], "Underline My devices on entry"
        click(win, 83, 156)
        assert current_filter("devices-favorites") == [83], "Move the underline with the active filter"
        click(win, 198, 156)
        key(win, 0x1b)
        home_click(win, "language")
        menu_items(win, "settings", select=502 if system_dark() else 503)
        open_devices(win)
        time.sleep(0.25)
        assert current_filter("devices-example-other") == [198]
        fill(search, "工作")
        time.sleep(0.1)
        click(win, 630, 288)
        assert value_of(user.GetDlgItem(win, 101)) == targets[2]
        assert not (Path(folder) / "CorgiDesk" / "history.txt").exists()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as root, closing(listener()) as server:
        exercise(root, server)
    with tempfile.TemporaryDirectory() as root, ExitStack() as stack:
        example_devices(root, stack)
