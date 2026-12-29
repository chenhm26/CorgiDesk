"""An explicit Ctrl+C must never publish an unchanged Mac selection on Windows."""
from contextlib import closing
from pathlib import Path
from struct import pack
import sys
import tempfile
import time

from apple_desktop import display_layout
from apple_peer import COMMANDS, FRAME, archive, field, message, reply, request
from loopback import listener, secure_desktop, update
from paste_ui import control, copy_shortcut
from ui_smoke import (desktop, fill, find_viewer, key, mouse, paint_controls, quiet_environment,
                      send, toolbar_point, user, wait_for, wait_for_desktop, wait_for_keyboard)
from ui_viewer import launch_viewer


def exercise(proc, server):
    win = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(win, 101))
    for i, value in enumerate((f"127.0.0.1:{server.getsockname()[1]}", "desktop", "test")):
        fill(user.GetDlgItem(win, 101 + i), value)
    send(win, 0x111, 1, 0)
    with closing(server.accept()[0]) as sock:
        sock.settimeout(4)
        peer = secure_desktop(sock, "mac", 3840, 2160, commands=COMMANDS | {34}, clipboard=True)
        def layout(screen):
            return update(display_layout(screen, 3840, 2160, pixels=(3840, 2160)))

        picture = desktop()
        peer.sendall(layout(14) + picture)
        wait_for_desktop(win)
        wait_for_keyboard(win)
        down, up = ("key", 1, 0xffeb), ("key", 0, 0xffeb)

        def toggle():
            mouse(win, *toolbar_point(win, "share_text"))
            paint_controls(win)
            wait_for_keyboard(win)

        def copied():
            return user.RemovePropW(win, "CorgiDeskTestCopied")

        def expect(events):
            received = [message(peer) for _ in events]
            assert received == events, received

        def barrier():
            key(win, 0x25)
            expect([("key", 1, 0xff51), ("key", 0, 0xff51)])

        def readback(text):
            peer.sendall(reply(request(peer), text))

        def verify_windows(text):
            control(win, "V")
            expect([down, ("send", archive(text))])
            readback(text)
            expect([up, down, ("key", 1, ord("v")), ("key", 0, ord("v")), up])

        toggle()
        barrier()
        # Two displays with identical pixel sizes. Hold the final result
        # until the other display is visible, then verify the local clipboard.
        peer.sendall(reply(copy_shortcut(win, peer), "first screen"))
        delayed = request(peer)
        peer.sendall(layout(42) + picture + reply(delayed, "wrong screen"))
        time.sleep(.45)
        paint_controls(win)
        assert not copied(), "A late copy from another display was published"
        barrier()
        # A pending comparison must not fetch the other screen's selection.
        token = copy_shortcut(win, peer)
        peer.sendall(reply(token, "old selection") + layout(14) + picture)
        time.sleep(.55)
        barrier()
        assert not copied()

        # The first copy has no session history. macOS keeps the old pasteboard
        # when the focused editor has no selection.
        old = "Mac 已有文字\n未选择"
        # A line-ending conversion is not a new selection.
        peer.sendall(reply(copy_shortcut(win, peer), old.replace("\n", "\r\n")))
        readback(old)
        time.sleep(.15)
        assert not copied(), "An empty first selection replaced the Windows clipboard"
        readback(old)
        time.sleep(.15)
        barrier()
        assert not copied(), "An unchanged selection was published on retry"

        # The user can still explicitly fetch the same string with F6.
        key(win, 0x75)
        readback(old)
        wait_for(copied)
        verify_windows(old)

        # The Mac clipboard can change without the viewer knowing. Compare this
        # action, not the previous successful copy. A slow first selection can
        # also leave the pasteboard temporarily empty while the app renders it.
        for index, interim in enumerate(("另一个应用", "")):
            toggle()
            toggle()
            before, fresh = "另一个应用", f"新选区 {index} 🐾"
            started = time.monotonic()
            peer.sendall(reply(copy_shortcut(win, peer), before))
            readback(interim)
            time.sleep(max(0, started + .45 - time.monotonic()))
            assert not copied(), "A slow copy briefly published stale text"
            readback(fresh)
            wait_for(copied)
            verify_windows(fresh)

        # A repeated Ctrl+C supersedes both the previous comparison and any
        # late result. Wait for both real chords before acknowledging either.
        stale = copy_shortcut(win, peer)
        latest = copy_shortcut(win, peer)
        assert latest != stale
        peer.sendall(reply(stale, "obsolete") + reply(latest, "before"))
        readback("after")
        wait_for(copied)
        verify_windows("after")

        # A malformed initial response isn't proof the next value is new.
        token = copy_shortcut(win, peer)
        peer.sendall(pack(">III", 0x1f000000, token, 8) + field(b"bad"))
        time.sleep(.4)
        barrier()
        assert not copied()
        verify_windows("after")

        # Local edits, a lost target, or revoked permission at either stage
        # stop the operation, including any delayed recheck.
        for stage in ("before", "after", "retry"):
            for change in ("Sequence", "Inactive", "Revoke"):
                token = copy_shortcut(win, peer)
                for _ in range(("before", "after", "retry").index(stage)):
                    peer.sendall(reply(token, "before"))
                    token = request(peer)
                prop = "CorgiDeskTest" + change
                if change == "Revoke":
                    toggle()
                else:
                    assert user.SetPropW(win, prop, 1)
                peer.sendall(reply(token, "should never be published"))
                time.sleep(.34 if stage == "before" else .16)
                barrier()
                assert not copied(), (stage, change)
                if change == "Revoke":
                    toggle()
                else:
                    assert user.RemovePropW(win, prop)
                verify_windows("after")

        # Keep the desktop alive but withhold the comparison response for
        # longer than the ten-second clipboard deadline. A late result must
        # not block the next genuine request or publish either old value.
        expired = copy_shortcut(win, peer)
        until = time.monotonic() + 11.3
        while time.monotonic() < until:
            peer.send_record(FRAME)
            time.sleep(.4)
        peer.sendall(reply(expired, "expired"))
        time.sleep(.35)
        barrier()
        assert not copied()
        verify_windows("after")
        peer.sendall(reply(copy_shortcut(win, peer), "after"))
        readback("recovered")
        wait_for(copied)
        verify_windows("recovered")

    send(win, 0x10, 0, 0)
    assert proc.wait(timeout=5) == 0


if __name__ == "__main__":
    if Path(sys.argv[1]).name.lower() != "clipboard_fixture.exe":
        raise RuntimeError("This test requires the memory clipboard fixture")
    with closing(listener()) as server, tempfile.TemporaryDirectory() as folder:
        proc = launch_viewer(sys.argv[1], quiet_environment(folder))
        try:
            exercise(proc, server)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
    print("Empty, slow, superseded, canceled and timed-out copies and explicit retrieval verified")
