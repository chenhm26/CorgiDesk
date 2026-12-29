"""Exercise the actual toolbar with a synthetic Mac and an in-memory Windows clipboard."""
from contextlib import closing
from pathlib import Path
from struct import pack
import sys
import tempfile
import time
import zlib

from access_ui import accessible
from apple_peer import COMMANDS, archive, field, message, reply, request
from loopback import listener, secure_desktop
from paste_ui import control, copy_shortcut
from tabs_ui import visible
from ui_smoke import (desktop, fill, find_viewer, key, menu_items, mouse, open_settings, paint_controls,
                      quiet_environment, send, size, snapshot, toolbar_point, user, wait_for, wait_for_desktop,
                      wait_for_keyboard)
from ui_viewer import launch_viewer


def exercise(proc, server):
    win = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(win, 101))
    down, up = ("key", 1, 0xffeb), ("key", 0, 0xffeb)
    sample = "会议纪要 · report\n2"

    def chord(c):
        return [down, ("key", 1, ord(c)), ("key", 0, ord(c)), up]

    def expect(events):
        actual = [message(peer) for _ in events]
        assert actual == events, actual

    def barrier():
        key(win, 0x25)
        expect([("key", 1, 0xff51), ("key", 0, 0xff51)])

    def toggle():
        mouse(win, *toolbar_point(win, "share_text"))
        paint_controls(win)

    for first in (True, False):
        for i, value in enumerate((f"127.0.0.1:{server.getsockname()[1]}", "desktop", "test")):
            fill(user.GetDlgItem(win, 101 + i), value)
        send(win, 0x111, 1, 0)
        with closing(server.accept()[0]) as sock:
            sock.settimeout(5)
            peer = secure_desktop(sock, "mac", 3840, 2160, commands=COMMANDS | {34}, clipboard=True)
            peer.sendall(desktop())
            wait_for_desktop(win)
            wait_for_keyboard(win)
            for letter in "CVAXZSF":
                control(win, letter)
                expect(chord(letter.lower()))
            time.sleep(.32)
            barrier()
            assert not user.GetWindowLongW(win, -20) & 0x10  # no WS_EX_ACCEPTFILES
            if not first:
                continue
            snapshot(win, "text-off")
            send(win, 0x112, 0x2100, 0)  # Focus toolbar, then text sharing
            key(win, 0x27)
            paint_controls(win)
            name, role, state = accessible(win)
            assert "Mac" in name and role == 0x2c and not state & 16, (name, role, state)
            assert "复制前后" in name or "before and after" in name, name
            key(win, 0x20)
            paint_controls(win)
            assert accessible(win)[2] & 16
            snapshot(win, "text-enabled")
            key(win, 0x1b)
            barrier()  # Grant itself must not fetch or publish anything.
            assert not user.GetWindowLongW(win, -20) & 0x10
            assert not user.GetPropW(win, "CorgiDeskTestFocusChecked")
            menu = menu_items(win, "transfer", layout=True)
            assert menu[:6] == [(69, False), (70, True), (None, False), (None, False),
                                (None, False), (71, True)], menu
            wait_for_keyboard(win)
            peer.sendall(reply(copy_shortcut(win, peer), "Previous clipboard"))
            peer.sendall(reply(request(peer), sample))
            wait_for(lambda: user.GetPropW(win, "CorgiDeskTestCopied"))
            assert user.RemovePropW(win, "CorgiDeskTestCopied")
            control(win, "V")
            expect([down, ("send", archive(sample))])
            peer.sendall(reply(request(peer), sample))
            expect([up] + chord("v"))

            # No selection can leave the last known Mac text untouched.
            # Read it twice without resending Command+C or overwriting Windows.
            peer.sendall(reply(copy_shortcut(win, peer), sample))
            for _ in range(2):
                peer.sendall(reply(request(peer), sample))
            time.sleep(.12)
            barrier()
            assert not user.GetPropW(win, "CorgiDeskTestCopied")

            # A slower app completes at 450 ms. Only the fresh result reaches
            # the local clipboard. Paste it back to check the actual contents.
            started = time.monotonic()
            peer.sendall(reply(copy_shortcut(win, peer), sample))
            peer.sendall(reply(request(peer), sample))
            time.sleep(max(0, .45 - (time.monotonic() - started)))
            assert not user.GetPropW(win, "CorgiDeskTestCopied")
            sample = "新版本 · 第二段"
            peer.sendall(reply(request(peer), sample))
            wait_for(lambda: user.RemovePropW(win, "CorgiDeskTestCopied"))
            control(win, "V")
            expect([down, ("send", archive(sample))])
            peer.sendall(reply(request(peer), sample))
            expect([up] + chord("v"))

            # Leaving the tab invalidates both a paste verification and a
            # pending copy, even when the reply arrives after returning.
            for paste in (True, False):
                if paste:
                    control(win, "V")
                    expect([down, ("send", archive(sample))])
                    late = request(peer)
                    expect([up])
                else:
                    peer.sendall(reply(copy_shortcut(win, peer), sample))
                    late = request(peer)
                key(win, 0x7b)
                blank = wait_for(lambda: visible(proc.pid, win))
                wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(blank, 101)))
                assert not user.IsWindowVisible(win)
                if paste:
                    peer.sendall(reply(late, sample))
                paint_controls(blank)
                scale = size(blank)[0] / 840
                mouse(blank, round(556 * scale), round(22 * scale))
                wait_for(lambda: not user.IsWindow(blank) and user.IsWindowVisible(win))
                wait_for_keyboard(win)
                if not paste:
                    peer.sendall(reply(late, "discard this late selection"))
                    time.sleep(.15)
                barrier()
                assert not user.GetPropW(win, "CorgiDeskTestCopied")
            # The original grant and the newer Windows text are still usable.
            control(win, "V")
            expect([down, ("send", archive(sample))])
            peer.sendall(reply(request(peer), sample))
            expect([up] + chord("v"))

            for flag in ("Files", "Image"):
                assert user.SetPropW(win, "CorgiDeskTest" + flag, 1)
                control(win, "V")
                expect([down, up])
                key(win, 0x76)  # F7 cannot fall back to a file label or the last text.
                barrier()
                assert not user.GetPropW(win, "CorgiDeskTestImageRead")
                assert user.RemovePropW(win, "CorgiDeskTest" + flag)

            # Finder may send a filename and icon without a URL. Neither F6 nor
            # Ctrl+C may write the label, ask for the path or begin a download.
            raw = (pack(">I", 2) + field(b"public.utf8-plain-text") + bytes(8) + field(b"secret.txt") +
                   field(b"com.apple.icns") + bytes(8) + field(b"icns"))
            for manual in (False, True):
                if manual:
                    key(win, 0x75)
                else:
                    peer.sendall(reply(copy_shortcut(win, peer), sample))
                peer.sendall(pack(">III", 0x1f000000, request(peer), len(raw)) + field(zlib.compress(raw)))
                time.sleep(.18)
                barrier()
                assert not user.GetPropW(win, "CorgiDeskTestCopied")
                assert not user.GetPropW(win, "CorgiDeskTestPublished")

            control(win, "V")
            expect([down, ("send", archive(sample))])
            token = request(peer)
            expect([up])
            toggle()
            peer.sendall(reply(token, sample))
            time.sleep(.14)
            barrier()  # Revoking before the read-back suppresses the delayed paste.
            control(win, "V")
            expect(chord("v"))
            toggle()
            key(win, 0x79)
            key(win, 0x79)
            control(win, "V")
            expect(chord("v"))
            toggle()
            # Manual transfers keep the shortcuts on the Mac. Turning text
            # sharing off and on again must not silently re-enable them.
            dialog = open_settings(win)
            send(user.GetDlgItem(dialog, 205), 0xf5, 0, 0)
            send(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
            wait_for_keyboard(win)
            toggle()
            send(win, 0x112, 0x2100, 0)
            key(win, 0x27)
            paint_controls(win)
            name, role, state = accessible(win)
            assert role == 0x2c and not state & 16
            assert "手动传文字" in name or "Manual transfers" in name, name
            key(win, 0x20)
            key(win, 0x1b)
            wait_for_keyboard(win)
            for letter in "CV":
                control(win, letter)
                expect(chord(letter.lower()))
            barrier()
            dialog = open_settings(win)
            keys = user.GetDlgItem(dialog, 205)
            assert not send(keys, 0xf0, 0, 0)
            send(keys, 0xf5, 0, 0)
            share = user.GetDlgItem(dialog, 211)
            assert not send(share, 0xf0, 0, 0)
            snapshot(dialog, "text-to-files")
            send(share, 0xf5, 0, 0)
            send(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
            wait_for(lambda: user.GetWindowLongW(win, -20) & 0x10)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 101)))
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 101)))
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
    print("One-click text sharing, format isolation, revocation and reconnect verified")
