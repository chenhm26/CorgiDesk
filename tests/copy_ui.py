"""Finder Ctrl+C into the file clipboard. No access to the interactive clipboard."""
from contextlib import closing
from pathlib import Path
from struct import pack, unpack
import sys
import tempfile
import time
import zlib

from ui_viewer import launch_viewer
from apple_desktop import setup
from apple_records import Records
from loopback import handshake, listener, read, rect, update
from paste_ui import control
from tabs_ui import visible
from ui_smoke import (fill, find_viewer, home_click, key, menu_items, mouse, paint_controls, quiet_environment,
                      restore_sharing, send, size, snapshot, transfer_dialog, user, value_of, wait_for,
                      wait_for_desktop, wait_for_keyboard)


def field(data):
    return pack(">I", len(data)) + data


def item(name):
    return (pack(">I", 2) + field(b"public.utf8-plain-text") + bytes(8) + field(name) +
            field(b"public.file-url") + bytes(8) + field(b"file:///Users/test/Downloads/" + name))


def exercise(proc, server, root):
    window = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(window, 101))
    time.sleep(0.12)
    home_click(window, "language")
    home_click(window, "clipboard")
    fill(user.GetDlgItem(window, 101), "127.0.0.1:" + str(server.getsockname()[1]))
    fill(user.GetDlgItem(window, 102), "fixture")
    fill(user.GetDlgItem(window, 103), "test")
    send(window, 0x111, 1, 0)
    with closing(server.accept()[0]) as peer:
        conn = Records(peer)
        assert handshake(peer, "mac", 16, 8, commands={18, 31, 33, 34}, channel=conn)
        assert setup(conn, "transfer")
        conn.send_record(update(rect(0, 0, 16, 8, 0, bytes(512))))

        def packet(n):
            first = read(conn, 1)
            while first == bytes([5]):
                read(conn, 5)
                first = read(conn, 1)
            return first + read(conn, n - 1)

        assert packet(10) == pack(">BB4H", 3, 1, 0, 0, 16, 8)
        wait_for_desktop(window)
        wait_for(lambda: user.GetWindowLongW(window, -20) & 0x10)

        def pasteboard(raw, lose_focus=False):
            op, number = unpack(">II", packet(8))
            assert op == 0x0b000000
            if lose_focus:
                user.RemovePropW(window, "CorgiDeskTestFocusChecked")
                assert user.SetPropW(window, "CorgiDeskTestInactive", 1)
            conn.send_record(pack(">III", 0x1f000000, number, len(raw)) + field(zlib.compress(raw)))

        def copy(raw, lose_focus=False, previous=None, *, previous_download=None):
            control(window, "C")
            first = packet(8)
            # A clipboard change can cancel the previous download before its
            # last block arrives. Accept only that transaction's exact cancel.
            if previous_download is not None and first[:2] == b"\x22\0":
                assert first + read(conn, 6) == message(5, previous_download)
                first = packet(8)
            assert first == pack(">BBxxI", 4, 1, 0xffeb), first.hex()
            pasteboard(previous or pack(">I", 1) + field(b"public.utf8-plain-text") + bytes(8) + field(b"previous"))
            for down, symbol in [(1, 99), (0, 99), (0, 0xffeb)]:
                assert packet(8) == pack(">BBxxI", 4, down, symbol)
            pasteboard(raw, lose_focus)

        # Finder on a real Mac sent only the label and icon, no file URL.
        name = b"Example-1.0-arm64.dmg"
        label = (pack(">I", 2) + field(b"public.utf8-plain-text") + bytes(8) + field(name) +
                 field(b"com.apple.icns") + bytes(8) + field(b"icns" + bytes(517118)))

        def finder(path, selected=label):
            if selected is not None:
                copy(selected)
            for down, symbol in [(1, 0xffeb), (1, 0xffe7), (1, 99), (0, 99), (0, 0xffe7), (0, 0xffeb)]:
                assert packet(8) == pack(">BBxxI", 4, down, symbol)
            pasteboard(pack(">I", 1) + field(b"public.utf8-plain-text") + bytes(8) + field(path))

        def message(cmd, tx, data=b""):
            return b"\x22\0" + field(pack(">HHI", 1, cmd, tx) + data)

        def read_request(name):
            kind, n, version, cmd, tx = unpack(">HIHHI", packet(14))
            assert (kind, version, cmd) == (0x2200, 1, 1), (name, cmd, tx)
            path = b"/Users/test/Downloads/" + name
            assert read(conn, n - 8) == pack(">IIH", 1, 0, len(path)) + path + b"\0"
            return tx

        def request(name, total, metadata=b""):
            tx = read_request(name)
            summary = pack(">II5QI", 1, 0, total, total, 1, 0, 0, 0)
            info = pack(">B41xQ44xHIHH", 1, total, 0o100644, 126, len(name), 0) + name + b"\0"
            conn.send_record(message(100, tx, summary) + message(101, tx, info + metadata))
            return tx

        def caches():
            return list((root / "CorgiDesk").glob("Clip-*"))

        def published():
            return user.GetPropW(window, "CorgiDeskTestPublished")

        def part():
            return list(root.rglob("*.part"))

        def has_notice():
            # The synthetic desktop is solid black behind the status text.
            width, height = size(window)
            dpi = user.GetDpiForWindow(window) / 96
            frame = snapshot(window, None)
            return len({frame(width // 2 + x, height - round(y * dpi))
                        for y in range(36, 66) for x in range(-60, 60)}) > 4

        # Explicit Finder commands fetch paths first, even when icons would be too large.
        menu_items(window, "transfer", select=66)
        finder(b"/Users/test/Downloads/A\n/Users/test/Downloads/B", None)
        dialog = transfer_dialog(window)
        assert "Downloads/B" in value_of(user.GetDlgItem(dialog, 402))
        for control_id in (403, 404, 406, 407, 408, 409, 410):
            assert not user.IsWindowVisible(user.GetDlgItem(dialog, control_id))
        assert not user.GetWindowLongW(user.GetDlgItem(dialog, 402), -16) & 0x200000
        snapshot(dialog, "review-copy")
        send(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
        for filename in [b"A", b"B"]:
            tx = request(filename, 0)
            conn.send_record(message(104, tx))
        wait_for(lambda: published() == 2)
        # Another program can replace one of the published files before Ctrl+C.
        cache, = caches()
        replacement = root / "replacement.txt"
        replacement.write_bytes(b"new local file")
        replacement.replace(cache / "A")
        send(window, 0x307, 0, 0)
        assert user.RemovePropW(window, "CorgiDeskTestPublished")
        wait_for(lambda: not (cache / "B").exists())
        assert (cache / "A").is_file(), "Clipboard cleanup deleted a replacement file"
        assert (cache / "A").read_bytes() == b"new local file"
        (cache / "A").unlink()
        cache.rmdir()
        wait_for(lambda: not caches())

        # Long paths must wrap, stay selectable as original paths and scroll to the end.
        menu_items(window, "transfer", select=62)
        names = [b"Long folder name " * 8 + str(i).encode() + b".pdf" for i in range(10)]
        pasteboard(b"".join(item(name.replace(b" ", b"%20")) for name in names))
        dialog = transfer_dialog(window)
        paths = user.GetDlgItem(dialog, 402)
        assert len(value_of(paths).splitlines()) == len(names)
        assert send(paths, 0xba, 0, 0) > len(names)  # EM_GETLINECOUNT includes wrapped lines
        assert user.GetWindowLongW(paths, -16) & 0x200000  # WS_VSCROLL only on overflow
        send(paths, 0x115, 7, 0)  # SB_BOTTOM
        send(paths, 0x115, 8, 0)  # SB_ENDSCROLL
        assert send(paths, 0xce, 0, 0) > 0 and value_of(paths).endswith("9.pdf")
        snapshot(dialog, "review-save")
        assert user.PostMessageW(paths, 0x100, 0x1b, 1)  # Esc cancels before opening the folder picker
        wait_for(lambda: not user.IsWindow(dialog))
        assert not caches()

        # The proposed target must be visible before sending anything.
        assert user.SetPropW(window, "CorgiDeskTestFiles", 1)
        (root / "one file.bin").write_bytes(b"data")
        (root / "文件.txt").write_bytes(b"more")
        menu_items(window, "transfer", select=68)
        finder(b"/Users/test/Chosen Folder", None)
        dialog = transfer_dialog(window)
        assert value_of(user.GetDlgItem(dialog, 403)) == "/Users/test/Chosen Folder"
        hint = value_of(user.GetDlgItem(dialog, 405))
        assert "访达选中" in hint or "Finder selection" in hint
        snapshot(dialog, "review-target")
        send(user.GetDlgItem(dialog, 8), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))
        # A previous selection in Finder is not evidence of the current folder on Ctrl+V.
        wait_for_keyboard(window)
        control(window, "V")
        for down in (1, 0):
            event = packet(8)
            assert event == pack(">BBxxI", 4, down, 0xffeb), (down, event.hex())
        dialog = transfer_dialog(window)
        assert value_of(user.GetDlgItem(dialog, 403)) == "~/Downloads"
        assert value_of(user.GetDlgItem(dialog, 405)) != hint
        assert user.PostMessageW(user.GetDlgItem(dialog, 2), 0x100, 0x0d, 1)
        wait_for(lambda: not user.IsWindow(dialog))
        wait_for_keyboard(window)
        assert user.RemovePropW(window, "CorgiDeskTestFiles")
        # A path-looking selection is still clipboard text.
        raw = pack(">I", 1) + field(b"public.utf8-plain-text") + bytes(8) + field(b"/Users/test/note")
        copy(raw)
        wait_for(lambda: user.GetPropW(window, "CorgiDeskTestCopied"))
        assert user.RemovePropW(window, "CorgiDeskTestCopied")
        assert not caches()
        # Do not send another shortcut into an inactive window.
        copy(label, lose_focus=True)
        wait_for(lambda: user.GetPropW(window, "CorgiDeskTestFocusChecked"))
        assert user.RemovePropW(window, "CorgiDeskTestInactive")
        # Unchanged Finder labels and URLs must not trigger the path shortcut,
        # a download or clipboard publication, even with full permission.
        pair = item(b"A") + item(b"B")
        second_label = label.replace(name, b"B" * len(name))
        for before, same in ((label, label), (pair, pair), (pair, item(b"B") + item(b"A")),
                             (label + second_label, second_label + label)):
            copy(same, previous=before)
            pasteboard(same)
            time.sleep(.12)
            key(window, 0x25)
            for down in (1, 0):
                assert packet(8) == pack(">BBxxI", 4, down, 0xff51)
            assert not caches() and not published() and not user.GetPropW(window, "CorgiDeskTestCopied")
        # A changed selection must never request the wrong file or publish the label.
        finder(b"/Users/test/Downloads/other.dmg")
        time.sleep(0.15)
        assert not caches() and not published() and not user.GetPropW(window, "CorgiDeskTestCopied")
        # A partial/mismatched response must not start a download of the first file.
        both = label + second_label
        finder(b"/Users/test/Downloads/" + name, both)
        time.sleep(0.12)
        assert not caches() and not published()
        finder(b"/Users/test/Downloads/" + name + b"\n/Users/test/Downloads/" + b"B" * len(name), both)
        for filename in [name, b"B" * len(name)]:
            tx = request(filename, 0)
            assert not published()
            conn.send_record(message(104, tx))
        wait_for(lambda: published() == 2)
        send(window, 0x307, 0, 0)
        assert user.RemovePropW(window, "CorgiDeskTestPublished")
        wait_for(lambda: not caches())
        # Resolve a real Finder label, then cancel while a chunk is on disk.
        finder(b"/Users/test/Downloads/" + name)
        tx = request(name, 100)
        conn.send_record(message(102, tx, field(b"partial")))
        wait_for(part)
        cache, = caches()
        unrelated = cache / name.decode()
        with unrelated.open("xb") as local:
            local.write(b"not part of this transfer")
        key(window, 0x79)
        assert packet(14) == message(5, tx)
        wait_for(lambda: not part())
        assert unrelated.read_bytes() == b"not part of this transfer"
        unrelated.unlink()
        cache.rmdir()
        wait_for(lambda: not caches())
        assert not published()
        key(window, 0x79)
        restore_sharing(window)
        # Once the fallback has resolved the path, switching apps is safe.
        finder(b"/Users/test/Downloads/" + name)
        tx = request(name, 3, bytes(263))
        send(window, 6, 0, 0)  # WM_ACTIVATE, WA_INACTIVE
        conn.send_record(message(102, tx, field(b"dmg")) + message(104, tx, bytes(4)))
        wait_for(lambda: published() == 1)
        send(window, 6, 1, 0)  # WA_ACTIVE
        cache, = caches()
        assert (cache / name.decode()).read_bytes() == b"dmg"
        assert not user.GetPropW(window, "CorgiDeskTestCopied")
        send(window, 0x307, 0, 0)  # WM_DESTROYCLIPBOARD
        assert user.RemovePropW(window, "CorgiDeskTestPublished")
        wait_for(lambda: not caches())

        def request_project():
            tx = read_request(b"Project")
            summary = pack(">II5QI", 0, 0, 5, 5, 1, 0, 2, 0)

            def header(label, depth, size=0):
                return pack(">B41xQ40xHHHIHH", 1 if size else 2, size, 0 if size else 16,
                            depth, 0o100644 if size else 0o40755, 126, len(label), 0) + label + b"\0"

            conn.send_record(message(100, tx, summary) + message(101, tx, header(b"Project", 0)) +
                             message(101, tx, header(b"empty", 1)) +
                             message(101, tx, header(b"test.txt", 1, 5)) + message(102, tx, field(b"abc")))
            return tx

        # A mixed selection publishes the folder and loose file, never the descendants.
        copy(item(b"Project/") + item(name))
        tx = request_project()
        wait_for(part)
        key(window, 0x79)
        assert packet(14) == message(5, tx)
        wait_for(lambda: not caches())
        assert not published()
        key(window, 0x79)
        restore_sharing(window)
        copy(item(b"Project/") + item(name))
        tx = request_project()
        wait_for(part)
        key(window, 0x7b)  # F12 hides the receiving tab.
        other = wait_for(lambda: visible(proc.pid, window))
        assert not user.IsWindowVisible(window)
        conn.send_record(message(102, tx, field(b"de")) + message(104, tx))
        tx = request(name, 0)
        assert not published()
        conn.send_record(message(104, tx))
        wait_for(lambda: published() == 2)
        cache, = caches()
        assert (cache / "Project" / "empty").is_dir()
        assert (cache / "Project" / "test.txt").read_bytes() == b"abcde"
        assert (cache / name.decode()).stat().st_size == 0
        assert user.IsWindowVisible(other) and not user.IsWindowVisible(window)
        assert not user.GetPropW(other, "CorgiDeskTestPublished")
        send(window, 0x307, 0, 0)
        assert user.RemovePropW(window, "CorgiDeskTestPublished")
        wait_for(lambda: not caches())
        paint_controls(other)
        scale = size(other)[0] / 840
        mouse(other, round(556 * scale), round(22 * scale))  # Close the blank tab.
        wait_for_keyboard(window)
        assert not has_notice(), "Clipboard replacement must clear the pending files-ready notice"

        # Finder can return only names for a multi-selection. Plain text never
        # authorizes a download. The explicit menu command gets all three paths.
        names = ["说明 1.txt".encode(), b"Project", b"empty.txt"]
        copy(pack(">I", 1) + field(b"public.utf8-plain-text") + bytes(8) + field(b"\n".join(names)))
        wait_for(lambda: user.GetPropW(window, "CorgiDeskTestCopied"))
        assert user.RemovePropW(window, "CorgiDeskTestCopied")
        assert not published() and not caches()
        menu_items(window, "transfer", select=66)
        paths = [b"/Users/test/Downloads/" + filename for filename in names]
        finder(b"\n".join(paths), None)
        dialog = transfer_dialog(window)
        assert value_of(user.GetDlgItem(dialog, 402)).splitlines() == [path.decode() for path in paths]
        assert not caches()
        send(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
        first_tx = request(names[0], 4)
        conn.send_record(message(102, first_tx, field(b"note")) + message(104, first_tx))
        folder_tx = request_project()
        assert not published()
        conn.send_record(message(102, folder_tx, field(b"de")) + message(104, folder_tx))
        last_tx = request(names[2], 0)
        assert len({first_tx, folder_tx, last_tx}) == 3
        assert not published()
        conn.send_record(message(104, last_tx))
        wait_for(lambda: published() == 3)
        cache, = caches()
        assert {p.name for p in cache.iterdir()} == {n.decode() for n in names}
        assert (cache / names[0].decode()).read_bytes() == b"note"
        assert (cache / "Project" / "empty").is_dir()
        assert (cache / "Project" / "test.txt").read_bytes() == b"abcde"
        assert (cache / names[2].decode()).read_bytes() == b""
        send(window, 0x307, 0, 0)
        assert user.RemovePropW(window, "CorgiDeskTestPublished")
        wait_for(lambda: not caches())

        # A local Ctrl+C during the download must win.
        copy(item(name))
        tx = request(name, 3)
        wait_for(part)
        assert user.SetPropW(window, "CorgiDeskTestSequence", 1)
        conn.send_record(message(102, tx, field(b"abc")) + message(104, tx))
        wait_for(lambda: not caches())
        assert not published()
        assert user.RemovePropW(window, "CorgiDeskTestSequence")

        # The timer also protects newer Windows contents while the Mac is idle.
        copy(item(name), previous_download=tx)
        tx = request(name, 3)
        wait_for(part)
        send(window, 6, 0, 0)  # WM_ACTIVATE, WA_INACTIVE
        assert user.SetPropW(window, "CorgiDeskTestSequence", 1)
        assert packet(14) == message(5, tx)
        wait_for(lambda: not caches())
        assert not published()
        assert user.RemovePropW(window, "CorgiDeskTestSequence")
        send(window, 6, 1, 0)  # WA_ACTIVE

        # Minimize halfway through a large file. The next file and the final
        # CF_HDROP must both be delivered before the window is restored.
        second = "说明.txt".encode()
        total = 180_800_000
        copy(item(name) + item(second))
        tx = request(name, total)
        compressor = zlib.compressobj(1)
        for offset in range(0, total, 65536):
            count = min(65536, total - offset)
            if offset < total // 2 <= offset + count:
                wait_for(part)
                send(window, 0x112, 0xf020, 0)  # SC_MINIMIZE
                wait_for(lambda: user.IsIconic(window))
            block = bytes([offset // 65536 % 251]) * count
            payload = compressor.compress(block) + compressor.flush(zlib.Z_SYNC_FLUSH)
            conn.send_record(message(103, tx, pack(">HI", 1, count) + field(payload)))
        conn.send_record(message(104, tx))
        tx = request(second, 4)
        assert not published() and not user.GetPropW(window, "CorgiDeskTestCopied")
        conn.send_record(message(102, tx, field(b"done")) + message(104, tx))
        wait_for(lambda: published() == 2)
        assert user.IsIconic(window)
        time.sleep(3.8)  # Longer than the normal 3.5 s notice lifetime.
        send(window, 0x112, 0xf120, 0)  # SC_RESTORE
        wait_for(lambda: not user.IsIconic(window))
        wait_for_keyboard(window)
        assert has_notice(), "A background copy must report completion on return"
        cache, = caches()
        first = cache / name.decode()
        assert first.stat().st_size == total and (cache / second.decode()).read_bytes() == b"done"
        with first.open("rb") as stream:
            for offset in range(0, total, 65536):
                count = min(65536, total - offset)
                assert stream.read(count) == bytes([offset // 65536 % 251]) * count
        assert not part()
        # Clipboard ownership, not connection lifetime, determines cache lifetime.
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 101)))
    assert first.exists()
    send(window, 0x307, 0, 0)  # WM_DESTROYCLIPBOARD
    wait_for(lambda: not caches())
    send(window, 0x10, 0, 0)
    assert proc.wait(timeout=5) == 0


if __name__ == "__main__":
    if Path(sys.argv[1]).name.lower() != "clipboard_fixture.exe":
        raise RuntimeError("This test requires the memory clipboard fixture")
    with closing(listener()) as server, tempfile.TemporaryDirectory() as folder:
        proc = launch_viewer(sys.argv[1], quiet_environment(folder))
        try:
            exercise(proc, server, Path(folder))
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
