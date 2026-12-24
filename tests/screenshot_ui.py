"""Check image Ctrl+V on a single encrypted connection with a private fake clipboard."""
from contextlib import closing
from struct import pack
import sys
import tempfile
import time
import zlib

from apple_peer import archive, field, message, reply, request
from loopback import listener
from paste_ui import control
from shortcuts_ui import active_desktop
from tabs_ui import tap, visible
from ui_smoke import (fill, find_viewer, key, menu_items, open_settings, quiet_environment,
                      restore_sharing, send, user, wait_for, wait_for_desktop, wait_for_keyboard)
from ui_viewer import launch_viewer


def exercise(proc, server):
    win = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(win, 101))
    for index, value in enumerate([f"127.0.0.1:{server.getsockname()[1]}", "desktop", "test"]):
        fill(user.GetDlgItem(win, 101 + index), value)
    send(win, 0x111, 1, 0)
    with active_desktop(server) as (peer, transmit):
        wait_for_desktop(win)
        wait_for_keyboard(win)
        down, up = ("key", 1, 0xffeb), ("key", 0, 0xffeb)
        paste = [down, ("key", 1, ord("v")), ("key", 0, ord("v")), up]

        def prop(name):
            assert user.SetPropW(win, "CorgiDeskTest" + name, 1)

        def clear(name):
            return user.RemovePropW(win, "CorgiDeskTest" + name)

        def barrier():
            key(win, 0x25)
            assert [message(peer), message(peer)] == [("key", 1, 0xff51), ("key", 0, 0xff51)]

        def start(hotkey=True):
            if hotkey:
                control(win, "V")
                assert message(peer) == down
            else:
                menu_items(win, "transfer", select=61)
            kind, data = message(peer)
            assert kind == "send" and b"public.png" in data and b"\x89PNG" in data
            token = request(peer)
            if hotkey:
                assert message(peer) == up
            clear("FocusChecked")
            return token, data

        def confirm(pending, mismatch=False):
            token, raw = pending
            if mismatch:
                raw = pack(">I", 1) + field(b"public.png") + bytes(8) + field(b"unrelated")
            transmit(pack(">III", 0x1f000000, token, len(raw)) + field(zlib.compress(raw)))
            time.sleep(.14)

        prop("Image")
        control(win, "V")
        assert [message(peer) for _ in paste] == paste  # Mac-local while sharing is off.
        assert not clear("ImageRead")
        restore_sharing(win)
        prop("SwitchDuringRead")
        control(win, "V")
        assert [message(peer), message(peer)] == [down, up]
        assert clear("ImageRead") and not clear("SwitchDuringRead")
        barrier()
        confirm(start())
        assert [message(peer) for _ in paste] == paste
        assert clear("ImageRead")
        barrier()
        confirm(start(), mismatch=True)
        barrier()
        for flag in ("Inactive", "Sequence"):
            pending = start()
            prop(flag)
            confirm(pending)
            barrier()
            assert clear(flag)
        pending = start()
        barrier()  # Moving the caret invalidates the paste even if focus stays put.
        confirm(pending)
        barrier()
        confirm(start(False))  # The menu only offers an image to the clipboard.
        barrier()
        pending = start()
        menu_items(win, "transfer", select=64)
        confirm(pending)
        barrier()
        key(win, 0x75)
        transmit(reply(request(peer), "table"))
        wait_for(lambda: clear("Copied"))
        prop("Mixed")
        control(win, "V")
        assert message(peer) == down
        assert message(peer) == ("send", archive("table"))
        transmit(reply(request(peer), "table"))
        assert [message(peer) for _ in range(5)] == [up, *paste]
        assert clear("Mixed")

        def copy_again(second):
            control(win, "C")
            assert [message(peer) for _ in range(4)] == [
                down, ("key", 1, ord("c")), ("key", 0, ord("c")), up]
            transmit(reply(request(peer), "table"))
            # What we just pasted can still be on the Mac. One delayed recheck
            # must not issue another Command+C or overwrite the local clipboard.
            token = request(peer)
            assert not clear("Copied")
            transmit(reply(token, second))

        copy_again("table")
        time.sleep(.2)
        assert not clear("Copied")
        copy_again("new selection")
        wait_for(lambda: clear("Copied"))
        key(win, 0x75)  # F6 permits a deliberate repeat of the same text.
        transmit(reply(request(peer), "new selection"))
        wait_for(lambda: clear("Copied"))
        pending = start()
        key(win, 0x79)  # View only revokes sharing and invalidates a late echo.
        confirm(pending)
        key(win, 0x79)
        barrier()
        d = open_settings(win)
        assert not send(user.GetDlgItem(d, 211), 0xf0, 0, 0)
        send(user.GetDlgItem(d, 2), 0xf5, 0, 0)
        wait_for_keyboard(win)
        restore_sharing(win)
        pending = start()
        key(win, 0x7b)
        other = wait_for(lambda: visible(proc.pid, win))
        wait_for(lambda: user.GetDlgItem(other, 101))
        confirm(pending)
        tap(other, 85)
        wait_for(lambda: user.IsWindowVisible(win))
        wait_for_keyboard(win)
        barrier()  # A late image echo can never follow us to a different tab.


if __name__ == "__main__":
    with closing(listener()) as server, tempfile.TemporaryDirectory() as folder:
        p = launch_viewer(sys.argv[1], quiet_environment(folder), activate=True)
        try:
            exercise(p, server)
        finally:
            if p.poll() is None:
                p.kill()
                p.wait()
    print("Verified screenshot paste, cancellation, clipboard changes and Mac-local shortcuts passed")
