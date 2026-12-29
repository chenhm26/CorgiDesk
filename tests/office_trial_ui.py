"""Run the Chinese trial in one isolated viewer, without a real Mac or Windows clipboard."""
from contextlib import closing
import os
from pathlib import Path
from struct import pack, unpack
import sys
import tempfile
import zlib

from apple_peer import COMMANDS, FRAME, archive, field, message, reply, request
from loopback import listener, read, secure_desktop
from paste_ui import control, copy_shortcut
from tabs_ui import form
from ui_smoke import (find_viewer, key, menu_items, mouse, owned_dialog, paint_controls, quiet_environment,
                      send, toolbar_point, transfer_dialog, user, value_of, wait_for,
                      wait_for_desktop, wait_for_keyboard)
from ui_viewer import launch_viewer


def chord(*symbols):
    return [("key", 1, s) for s in symbols] + [("key", 0, s) for s in reversed(symbols)]


def expect(peer, events):
    actual = [message(peer) for _ in events]
    assert actual == events, (actual, events)


def allow_files(win):
    label = menu_items(win, "transfer", select=71)
    assert label in ("共享设置…", "Sharing settings…"), label
    dialog = owned_dialog(win, 211)
    files = user.GetDlgItem(dialog, 211)
    assert user.IsWindowEnabled(files) and not send(files, 0xf0, 0, 0)
    send(files, 0xf5, 0, 0)
    assert user.PostMessageW(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
    wait_for(lambda: not user.IsWindow(dialog))
    # A grant reopens Transfer. Close it without selecting an action.
    assert menu_items(win, "transfer", already_open=True, layout=True)[3] == (None, True)
    wait_for_keyboard(win)


def review_selection(win, peer, name):
    label = menu_items(win, "transfer", select=66)
    assert label in ("从访达复制到剪贴板…", "Copy from Finder to clipboard…"), label
    expect(peer, chord(0xffeb, 0xffe7, ord("c")))
    path = b"/Users/test/Downloads/" + name
    peer.send_record(reply(request(peer), path.decode()))
    dialog = transfer_dialog(win)
    assert value_of(user.GetDlgItem(dialog, 402)).splitlines() == [path.decode()]
    return dialog, path


def send_file(peer, path, name, data):
    kind, length, version, op, tx = unpack(">HIHHI", read(peer, 14))
    assert (kind, version, op) == (0x2200, 1, 1)
    assert read(peer, length - 8) == pack(">IIH", 1, 0, len(path)) + path + b"\0"

    def packet(command, body=b""):
        return b"\x22\0" + field(pack(">HHI", 1, command, tx) + body)

    size = len(data)
    summary = pack(">II5QI", 1, 0, size, size, 1, 0, 0, 0)
    info = pack(">B41xQ44xHIHH", 1, size, 0o100644, 126, len(name), 0) + name + b"\0"
    peer.send_record(packet(100, summary) + packet(101, info) + packet(102, field(data)) + packet(104))


def exercise(win, peer, root):
    def caches():
        return list((root / "CorgiDesk").glob("Clip-*"))

    def accepts_files():
        return user.GetWindowLongW(win, -20) & 0x10

    def no_files():
        assert not user.GetPropW(win, "CorgiDeskTestPublished") and not caches()
        assert not user.GetPropW(win, "CorgiDeskTestCopied")

    # Use Windows IME result messages while clipboard sharing is still off.
    assert not accepts_files()
    assert menu_items(win, "ime", select=8) in ("Windows 输入法", "Windows IME")
    wait_for_keyboard(win)
    title = "周五清单"
    send(win, 0x10d, 0, 0)
    for char in title:
        send(win, 0x286, ord(char), 1)
    send(win, 0x10e, 0, 0)
    for char in title:
        expect(peer, chord(0x01000000 | ord(char)))
    key(win, 0x0d)
    expect(peer, chord(0xff0d))
    assert not user.GetPropW(win, "CorgiDeskTestFocusChecked")
    name = (title + ".txt").encode()
    print("IME characters and single confirmation verified before sharing")

    # F6 seeds only the memory clipboard. No host clipboard APIs are used.
    sample = "周五 15 点，带上 Plan B。"
    mouse(win, *toolbar_point(win, "share_text"))
    paint_controls(win)
    wait_for_keyboard(win)
    key(win, 0x75)
    peer.send_record(reply(request(peer), sample))
    wait_for(lambda: user.RemovePropW(win, "CorgiDeskTestCopied"))
    assert not accepts_files() and not caches()
    control(win, "V")
    assert message(peer) == ("key", 1, 0xffeb)
    kind, raw = message(peer)
    assert kind == "send" and raw == archive(sample)
    document = raw[len(archive("")):]
    peer.send_record(reply(request(peer), document.decode()))
    expect(peer, [("key", 0, 0xffeb)] + chord(0xffeb, ord("v")))
    control(win, "S")
    expect(peer, chord(0xffeb, ord("s")))
    assert not accepts_files()
    no_files()
    print("Verified one paste and one save chord under text-only sharing")

    # Finder may supply only a name and icon. Observe the focus check made
    # when processing each reply, without sleeping or inspecting any user data.
    raw = (pack(">I", 2) + field(b"public.utf8-plain-text") + bytes(8) + field(name) +
           field(b"com.apple.icns") + bytes(8) + field(b"icns"))

    def selection(token):
        user.RemovePropW(win, "CorgiDeskTestFocusChecked")
        peer.send_record(pack(">III", 0x1f000000, token, len(raw)) + field(zlib.compress(raw)))
        wait_for(lambda: user.RemovePropW(win, "CorgiDeskTestFocusChecked"))

    peer.send_record(reply(copy_shortcut(win, peer), sample))
    selection(request(peer))
    no_files()
    allow_files(win)
    wait_for(accepts_files)
    no_files()

    # After file access is granted, the original selection is unchanged
    # before the key, after the key and on the delayed read-back.
    selection(copy_shortcut(win, peer))
    selection(request(peer))
    selection(request(peer))
    no_files()
    dialog, _ = review_selection(win, peer, name)
    send(user.GetDlgItem(dialog, 2), 0xf5, 0, 0)
    wait_for(lambda: not user.IsWindow(dialog))
    wait_for_keyboard(win)
    no_files()
    dialog, path = review_selection(win, peer, name)
    no_files()
    send(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
    send_file(peer, path, name, document)
    wait_for(lambda: user.GetPropW(win, "CorgiDeskTestPublished") == 1)
    cache, = caches()
    result, = cache.iterdir()
    assert result.name == "周五清单.txt" and result.read_bytes() == sample.encode()
    assert not user.GetPropW(win, "CorgiDeskTestCopied")
    send(win, 0x307, 0, 0)  # WM_DESTROYCLIPBOARD
    assert user.RemovePropW(win, "CorgiDeskTestPublished")
    wait_for(lambda: not caches())
    assert not list(root.rglob("*.part"))
    print("Verified one Chinese filename, exact UTF-8 contents and cleanup")


def run(exe):
    if not __debug__ or os.environ.get("CORGIDESK_ISOLATED_UI") != "1" or exe.name != "clipboard_fixture.exe":
        raise RuntimeError("Requires assertions, an isolated desktop and the memory clipboard fixture")
    with tempfile.TemporaryDirectory() as folder, closing(listener()) as server:
        proc = launch_viewer(exe, quiet_environment(folder), activate=True)
        try:
            win = wait_for(lambda: find_viewer(proc.pid))
            wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 101)))
            form(win, server)
            send(win, 0x111, 1, 0)
            with closing(server.accept()[0]) as sock:
                sock.settimeout(5)
                peer = secure_desktop(sock, "mac", 16, 16, commands=COMMANDS | {34},
                                      clipboard=True, password=b"test-secret")
                peer.send_record(FRAME)
                wait_for_desktop(win)
                wait_for_keyboard(win)
                exercise(win, peer, Path(folder))
                mouse(win, *toolbar_point(win, "disconnect"))
                wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 101)))
                assert not send(user.GetDlgItem(win, 103), 0x0e, 0, 0)
            send(win, 0x10, 0, 0)
            assert proc.wait(timeout=5) == 0
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()


if __name__ == "__main__":
    os.environ["CORGIDESK_ISOLATED_UI"] = "1"
    run(Path(sys.argv[1]))
