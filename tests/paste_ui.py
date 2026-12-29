"""Exercise real paste keys on the viewer linked to a test-only memory clipboard."""
from contextlib import closing
from pathlib import Path
from struct import pack
import zlib
import sys
import tempfile
import time

from ui_viewer import launch_viewer
from apple_peer import COMMANDS, STATUS, archive, field, message, reply, request
from loopback import listener, secure_desktop
from ui_smoke import (desktop, fill, find_viewer, key, quiet_environment, restore_sharing, send, user, wait_for,
                      wait_for_desktop, WM_KEYDOWN, WM_KEYUP)


def control(window, letter):
    send(window, WM_KEYDOWN, 0x11, 1)
    key(window, ord(letter))
    send(window, WM_KEYUP, 0x11, 1)


def copy_shortcut(window, peer):
    """Check that a comparison read never holds up the actual Mac shortcut."""
    control(window, "C")
    assert message(peer) == ("key", 1, 0xffeb)
    before = request(peer)
    assert [message(peer) for _ in range(3)] == [
        ("key", 1, ord("c")), ("key", 0, ord("c")), ("key", 0, 0xffeb)]
    return before


def exercise(proc, server):
    window = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(window, 101))
    time.sleep(0.12)
    fill(user.GetDlgItem(window, 101), "127.0.0.1:" + str(server.getsockname()[1]))
    fill(user.GetDlgItem(window, 102), "desktop")
    fill(user.GetDlgItem(window, 103), "test")
    send(window, 0x111, 1, 0)
    with closing(server.accept()[0]) as peer:
        peer = secure_desktop(peer, "mac", 3840, 2160, commands=COMMANDS, clipboard=True)
        peer.sendall(desktop())
        wait_for_desktop(window)
        time.sleep(0.15)

        # Negotiating clipboard support must not authorize a transfer.
        peer.sendall(STATUS + reply(0, "unsolicited"))
        key(window, 0x76)
        assert [message(peer), message(peer)] == [("key", 1, 0xffc4), ("key", 0, 0xffc4)]
        assert not user.GetPropW(window, "CorgiDeskTestCopied")
        assert not user.GetPropW(window, "CorgiDeskTestFocusChecked")
        restore_sharing(window)
        # Focus can return before DialogBox hands the new permissions back to the viewer.
        # Queue F6 like a real keystroke instead of re-entering the closing dialog via SendMessage.
        for event in (WM_KEYDOWN, WM_KEYUP):
            assert user.PostMessageW(window, event, 0x75, 1)
        sample = "CorgiDesk 中文🙂\nsecond line"
        peer.sendall(reply(request(peer), sample))
        wait_for(lambda: user.GetPropW(window, "CorgiDeskTestCopied"))

        def transfer(text, lost_focus=False, paste=True):
            offer = message(peer)
            assert offer == ("send", archive(sample)), offer
            token = request(peer)
            if lost_focus:
                assert user.SetPropW(window, "CorgiDeskTestInactive", 1)
            if paste:
                assert user.RemovePropW(window, "CorgiDeskTestFocusChecked")
            peer.sendall(reply(token, text))
            if paste:
                wait_for(lambda: user.GetPropW(window, "CorgiDeskTestFocusChecked"))
            else:
                time.sleep(0.12)
            if lost_focus:
                assert user.RemovePropW(window, "CorgiDeskTestInactive")

        # F7 only offers the text. Ctrl+V must wait for the matching reply.
        key(window, 0x76)
        transfer(sample, paste=False)
        down = ("key", 1, 0xffeb)
        up = ("key", 0, 0xffeb)
        control(window, "V")
        assert message(peer) == down
        transfer("unrelated")
        assert message(peer) == up
        control(window, "V")
        assert message(peer) == down
        transfer(sample, lost_focus=True)
        assert message(peer) == up
        control(window, "V")
        assert message(peer) == down
        transfer(sample)
        assert [message(peer) for _ in range(5)] == [
            up, down, ("key", 1, ord("v")), ("key", 0, ord("v")), up]
        # Without file transfer support a file label must not replace the clipboard.
        assert user.RemovePropW(window, "CorgiDeskTestCopied")
        peer.sendall(reply(copy_shortcut(window, peer), sample))
        token = request(peer)
        raw = archive("Installer.dmg") + pack(">I", 1) + field(b"public.file-url") + bytes(8) + field(b"file:///a")
        peer.sendall(pack(">III", 0x1f000000, token, len(raw)) + field(zlib.compress(raw)))
        time.sleep(0.15)
        key(window, 0x76)
        transfer(sample, paste=False)
        assert not user.GetPropW(window, "CorgiDeskTestCopied")
        assert not user.GetPropW(window, "CorgiDeskTestPublished")
        # Files must not fall back to text or paste without file transfer support.
        assert user.SetPropW(window, "CorgiDeskTestFiles", 1)
        control(window, "V")
        assert [message(peer), message(peer)] == [down, up]
        assert user.RemovePropW(window, "CorgiDeskTestFiles")
        assert not (user.GetWindowLongW(window, -20) & 0x10)
        key(window, 0x79)
        key(window, 0x76)
        control(window, "V")
        key(window, 0x79)
        key(window, 0x25)
        assert message(peer) == ("key", 1, 0xff51)
        assert message(peer) == ("key", 0, 0xff51)
    send(window, 0x10, 0, 0)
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
    print("Apple native F6, F7 and verified Ctrl+V passed with the test clipboard")
