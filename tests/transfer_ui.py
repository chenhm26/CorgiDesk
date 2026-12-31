"""Encrypted file queue using only synthetic files and a test clipboard."""
from contextlib import closing
from pathlib import Path
from struct import pack, unpack
import sys
import tempfile
import time

from ui_viewer import launch_viewer
from apple_desktop import display_layout, setup
from apple_records import Records
from apple_peer import reply
from loopback import handshake, listener, read, rect, update
from ui_smoke import (confirm_retry_exit, fill, find_viewer, home_click, key, menu_items, mouse, open_settings, owned_dialog, restore_sharing,
                      quiet_environment, screen_point, send, size, snapshot, system_dark, toolbar_point,
                      transfer_dialog, user, wait_for, wait_for_desktop, wait_for_keyboard, WM_KEYDOWN, WM_KEYUP, value_of)


def exercise(proc, server, folder):
    window = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(window, 101))
    time.sleep(0.12)
    home_click(window, "clipboard")
    fill(user.GetDlgItem(window, 101), "127.0.0.1:" + str(server.getsockname()[1]))
    fill(user.GetDlgItem(window, 102), "fixture")
    fill(user.GetDlgItem(window, 103), "test")
    send(window, 0x111, 1, 0)
    with closing(server.accept()[0]) as peer:
        conn = Records(peer)
        assert handshake(peer, "mac", 16, 8, commands={8, 18, 31, 33, 34}, channel=conn)
        assert setup(conn, "transfer")

        def packet(size):
            # Windows may report the pointer when the confirmation dialog opens or closes.
            first = read(conn, 1)
            while first == bytes([5]):
                assert read(conn, 5)[0] == 0
                first = read(conn, 1)
            return first + read(conn, size - 1)

        last_picture = time.monotonic()

        def picture(*extra):
            nonlocal last_picture
            now = time.monotonic()
            conn.send_record(update(*extra, rect(0, 0, 16, 8, 0, bytes(512))))
            response = packet(10)
            if response == pack(">BB4H", 3, 0, 0, 0, 1, 1):
                # The full refresh also answers an idle probe queued while
                # a local dialog was open. Still require the next request.
                assert now - last_picture >= 4.9
                response = packet(10)
            assert response == pack(">BB4H", 3, 1, 0, 0, 16, 8), response.hex()
            last_picture = now

        picture(display_layout(14, 16, 8))
        wait_for_desktop(window)
        assert user.SetPropW(window, "CorgiDeskTestFiles", 1)

        def accepts_drop():
            return bool(user.GetWindowLongW(window, -20) & 0x10)

        # Drops are enabled before the resize and first toolbar paint. A point
        # from the old form can land on the desktop, which also returns HTCLIENT.
        def transfer_ready():
            point = screen_point(window, *toolbar_point(window, "transfer"))
            return (send(window, 0x84, 0, point) == 1 and  # WM_NCHITTEST, HTCLIENT
                    point == screen_point(window, *toolbar_point(window, "transfer")))

        wait_for(accepts_drop)
        wait_for(transfer_ready)
        commands = menu_items(window, "transfer", dark=system_dark(), layout=True)
        assert commands == [(69, True), (70, True), (None, True), (None, True),
                            (None, True), (71, True)], commands
        assert {63, 67, 65, 68} == menu_items(window, "transfer", branch=2)
        assert {66, 62} == menu_items(window, "transfer", branch=3)
        assert {61, 60} == menu_items(window, "transfer", branch=4)
        wait_for_keyboard(window)
        key(window, 0x79)
        assert not accepts_drop()
        key(window, 0x79)
        assert not accepts_drop()
        # Granting from Transfer returns to the menu without reading or sending anything.
        menu_items(window, "transfer", select=71)
        panel = owned_dialog(window, 211)
        assert not user.IsWindowVisible(user.GetDlgItem(panel, 213))
        send(user.GetDlgItem(panel, 211), 0xf5, 0, 0)
        assert user.PostMessageW(user.GetDlgItem(panel, 1), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(panel))
        assert menu_items(window, "transfer", layout=True, already_open=True) == commands
        assert accepts_drop()
        picture()

        width, height = size(window)
        scale = user.GetDpiForWindow(window) / 96
        meter = (width // 2, height - round(90 * scale))
        idle = snapshot(window, "transfer-idle")(*meter)

        def paste(accept, target=None, shortcut=None):
            send(window, WM_KEYDOWN, 0x11, 1)
            assert user.PostMessageW(window, WM_KEYDOWN, ord("V"), 1)
            # Release Command before the local dialog. Never paste a path or a V on Mac.
            keys = packet(8) + packet(8)
            assert keys == b"".join(pack(">BBxxI", 4, down, 0xffeb) for down in (1, 0)), keys.hex()
            dialog = transfer_dialog(window)
            assert send(dialog, 0x400, 0, 0) & 0xffff == 2  # Enter defaults to Cancel
            path = wait_for(lambda: user.GetDlgItem(dialog, 403))
            assert value_of(path) == "~/Downloads"
            hint = user.GetDlgItem(dialog, 405)
            original = value_of(hint)
            assert "访达当前目录" in original or "current Finder folder" in original
            assert snapshot(window, "transfer-review-parent")(*meter) == idle, "Stale scan panel behind review"

            def choose(control, expected):
                button = user.GetDlgItem(dialog, control)
                assert button and user.IsWindowVisible(button), "The Mac folder must be selectable by mouse"
                w, h = size(button)
                mouse(button, w // 2, h // 2)
                assert value_of(path) == expected and user.IsWindow(dialog)
                assert value_of(hint) != original

            if not accept:
                summary = value_of(user.GetDlgItem(dialog, 401))
                assert ("3 个文件" in summary or "3 files" in summary) and "119.6 KiB" in summary
                assert "最高约 4 Mb/s" in summary or "up to ~4 Mb/s" in summary, summary
                assert "文件夹" not in summary and "folders" not in summary
                assert "修改时间" not in original and "modification" not in original
                assert not user.GetWindowLongW(user.GetDlgItem(dialog, 402), -16) & 0x200000
                snapshot(dialog, "review-default")
                for code, name in ((408, "Desktop"), (409, "Documents"), (410, "Pictures"), (407, "Downloads")):
                    choose(code, "~/" + name)
            if shortcut:
                choose(*shortcut)
            if target:
                paths = value_of(user.GetDlgItem(dialog, 402))
                assert "资料" in paths
                assert "隐藏" in original or "hidden" in original
                assert "修改时间" in original or "modification" in original
                assert "资料\\中文" in paths and "零.txt" not in paths
                fill(path, "/Users/test/../bad")
                send(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
                assert user.IsWindow(dialog) and value_of(hint) != original
                snapshot(dialog, "review-error")
                invalid = value_of(hint)
                choose(409, "~/Documents")
                assert value_of(hint) != invalid
                fill(path, target)
                assert value_of(hint) != invalid and value_of(path) == target
                assert "修改时间" in value_of(hint) or "modification" in value_of(hint)
                assert value_of(user.GetDlgItem(dialog, 402)) == paths
                snapshot(dialog, "review-upload")
            button = wait_for(lambda: user.GetDlgItem(dialog, 1 if accept else 2))
            send(button, 0xf5, 0, 0)
            wait_for(lambda: not user.IsWindow(dialog))
            send(window, WM_KEYUP, ord("V"), 1)
            send(window, WM_KEYUP, 0x11, 1)

        def file_packet():
            kind, n, version, cmd, tx = unpack(">HIHHI", packet(14))
            assert (kind, version) == (0x2200, 1)
            return cmd, tx, read(conn, n - 8)

        def message(expected):
            cmd, tx, data = file_packet()
            assert cmd == expected
            return tx, data

        def receive(name, destination="~/Downloads"):
            tx, target = message(2)
            assert target.endswith(destination.encode() + b"\0")
            assert message(100)[0] == tx
            assert message(101)[1].endswith(name.encode() + b"\0")
            assert message(102)[1][4:] == (folder / name).read_bytes()
            assert message(104) == (tx, bytes(4))
            return tx

        def acknowledge(tx):
            conn.sendall(pack(">HIHHIH", 0x2200, 10, 1, 200, tx, 0))

        def browse(dialog):
            button = user.GetDlgItem(dialog, 406)
            assert button and user.IsWindowVisible(button), "Choose a destination in Finder without typing"
            w, h = size(button)
            mouse(button, w // 2, h // 2)
            wait_for(lambda: not user.IsWindow(dialog) and user.IsWindowEnabled(window))
            assert snapshot(window, "finder-picker")(*meter) != idle

        def picker_click(use):
            x = width // 2 + round((224 if use else 108) * scale)
            y = height - round(60 * scale)
            # Back reopens a modal dialog. Post the release to avoid blocking on it.
            point = (y << 16) | x
            send(window, 0x201, 1, point)
            assert user.PostMessageW(window, 0x202, 0, point)

        def use_selection():
            picker_click(True)
            for down, symbol in [(1, 0xffeb), (1, 0xffe7), (1, 99), (0, 99), (0, 0xffe7), (0, 0xffeb)]:
                assert packet(8) == pack(">BBxxI", 4, down, symbol)
            op, token = unpack(">II", packet(8))
            assert op == 0x0b000000
            return token

        # Back retains the original queue and even a partially edited destination.
        menu_items(window, "transfer", select=65)
        dialog = transfer_dialog(window)
        paths = value_of(user.GetDlgItem(dialog, 402))
        fill(user.GetDlgItem(dialog, 403), "~/Documents/Draft/")
        browse(dialog)
        picker_click(False)
        dialog = transfer_dialog(window)
        assert value_of(user.GetDlgItem(dialog, 403)) == "~/Documents/Draft/"
        assert value_of(user.GetDlgItem(dialog, 402)) == paths
        browse(dialog)
        # A multiple selection must not use the first folder or start an upload.
        conn.send_record(reply(use_selection(), "/Users/demo/A\n/Users/demo/B"))
        picture()
        wait_for(lambda: user.IsWindowEnabled(window))
        snapshot(window, "finder-multiple")
        # Ignore a reply after the window loses focus and another one after Esc.
        token = use_selection()
        assert user.SetPropW(window, "CorgiDeskTestInactive", 1)
        user.RemovePropW(window, "CorgiDeskTestFocusChecked")
        conn.send_record(reply(token, "/Users/demo/stale"))
        wait_for(lambda: user.GetPropW(window, "CorgiDeskTestFocusChecked"))
        assert user.RemovePropW(window, "CorgiDeskTestInactive")
        assert user.IsWindowEnabled(window)
        snapshot(window, "finder-inactive")
        token = use_selection()
        assert user.PostMessageW(window, WM_KEYDOWN, 0x1b, 1)
        dialog = transfer_dialog(window)
        conn.send_record(reply(token, "/Users/demo/late"))
        picture()
        assert value_of(user.GetDlgItem(dialog, 403)) == "~/Documents/Draft/"
        browse(dialog)
        # A click in the remote desktop should still reach Finder.
        mouse(window, width // 2, height // 2)
        # Closing the picker can put a hover before the press, as in packet().
        press = read(conn, 6)
        while press[:2] == bytes([5, 0]):
            press = read(conn, 6)
        assert press[:2] == bytes([5, 1]), press.hex()
        assert read(conn, 6) == bytes([5, 0]) + press[2:]
        selected = "/Users/demo/Documents/Work/2026/备份文件/设计与研发/工作/项目 A"
        conn.send_record(reply(use_selection(), selected))
        dialog = transfer_dialog(window)
        destination = user.GetDlgItem(dialog, 403)
        assert value_of(destination) == selected
        # Check the last component's actual x positions (EM_POSFROMCHAR).
        for index in (selected.rfind("/") + 1, len(selected) - 1):
            assert (send(destination, 0xd6, index, 0) & 0xffff) < size(destination)[0]
        assert value_of(user.GetDlgItem(dialog, 402)) == paths
        hint = value_of(user.GetDlgItem(dialog, 405))
        assert "访达选中" in hint or "Finder selection" in hint
        snapshot(dialog, "finder-picked")
        picture()  # No file data until explicitly confirmed.
        send(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
        for filename in ("one file.bin", "文件.txt"):
            acknowledge(receive(filename, selected))
        picture()

        # Changing the Windows clipboard or entering view-only mode stops the pending batch.
        menu_items(window, "transfer", select=65)
        browse(transfer_dialog(window))
        assert user.SetPropW(window, "CorgiDeskTestSequence", 1)
        picker_click(True)
        wait_for(lambda: snapshot(window, "finder-changed")(*meter) == idle)
        assert user.RemovePropW(window, "CorgiDeskTestSequence")
        picture()
        menu_items(window, "transfer", select=65)
        browse(transfer_dialog(window))
        wait_for_keyboard(window)
        key(window, 0x79)
        assert not accepts_drop()
        key(window, 0x79)
        assert not accepts_drop()
        restore_sharing(window)
        assert accepts_drop()
        picture()

        for name in ("Project.pdf", "Project (1).pdf", "Notes.pdf"):
            (folder / name).write_bytes(bytes(40824))
        assert user.SetPropW(window, "CorgiDeskTestDocuments", 1)
        # A resolution override must not hide an active upload limit.
        menu_items(window, "quality", select=6)
        menu_items(window, "resolution", select=11)
        assert 6 in menu_items(window, "quality", checked=True)
        assert 11 in menu_items(window, "resolution", checked=True)
        paste(False)
        menu_items(window, "quality", select=7)
        assert 6 not in menu_items(window, "quality", checked=True)
        assert user.RemovePropW(window, "CorgiDeskTestDocuments")
        picture()
        # Neither an unverified default nor a clipboard replaced during review may start an upload.
        menu_items(window, "transfer", select=65)
        dialog = transfer_dialog(window)
        assert "4 Mb/s" not in value_of(user.GetDlgItem(dialog, 401))
        assert user.SetPropW(window, "CorgiDeskTestSequence", 1)
        send(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))
        picture()
        assert user.RemovePropW(window, "CorgiDeskTestSequence")
        paste(True)
        tx = receive("one file.bin")
        # Going to the task list discards draft edits and keeps the pending receipt valid.
        panel = open_settings(window)
        tasks = user.GetDlgItem(panel, 213)
        assert tasks and user.IsWindowVisible(tasks)
        send(user.GetDlgItem(panel, 211), 0xf5, 0, 0)
        assert user.PostMessageW(tasks, 0xf5, 0, 0)
        dialog = owned_dialog(window, 901)
        assert not user.IsWindow(panel)
        send(user.GetDlgItem(dialog, 2), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))
        assert accepts_drop()
        picture()
        # Inspecting or cancelling settings must not invalidate an outstanding receipt.
        for close in (2, 1):
            panel = open_settings(window)
            assert send(user.GetDlgItem(panel, 211), 0xf0, 0, 0)
            send(user.GetDlgItem(panel, close), 0xf5, 0, 0)
            wait_for(lambda: not user.IsWindow(panel))
            picture()
        panel = open_settings(window)
        send(user.GetDlgItem(panel, 211), 0xf5, 0, 0)
        user.PostMessageW(user.GetDlgItem(panel, 1), 0xf5, 0, 0)
        confirm = owned_dialog(window, 402)
        assert send(confirm, 0x400, 0, 0) & 0xffff == 2
        send(user.GetDlgItem(confirm, 2), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(confirm))
        assert accepts_drop()
        picture()
        # An update must not cut off the upload or discard the next queued file.
        menu_items(window, "app", select=87)
        panel = owned_dialog(window, 1103)
        send(user.GetDlgItem(panel, 1), 0xf5, 0, 0)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(panel, 1103)))
        assert not user.IsWindowEnabled(user.GetDlgItem(panel, 1))
        send(user.GetDlgItem(panel, 1103), 0xf5, 0, 0)
        wait_for(lambda: value_of(user.GetDlgItem(panel, 1104)) in ("取消更新", "Cancel update"))
        send(user.GetDlgItem(panel, 2), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(panel))
        assert not (folder / "CorgiDesk" / "installed").exists()
        picture()  # The second file must wait for the Mac acknowledgement.
        wait_for_keyboard(window)
        key(window, 0x79)
        assert message(5) == (tx, b"")
        key(window, 0x79)
        restore_sharing(window)
        acknowledge(tx)
        picture()
        # Explicit confirmation revokes sharing and stops the active batch.
        paste(True)
        tx = receive("one file.bin")
        panel = open_settings(window)
        send(user.GetDlgItem(panel, 211), 0xf5, 0, 0)
        user.PostMessageW(user.GetDlgItem(panel, 1), 0xf5, 0, 0)
        confirm = owned_dialog(window, 402)
        send(user.GetDlgItem(confirm, 1), 0xf5, 0, 0)
        wait_for(lambda: not accepts_drop())
        assert message(5) == (tx, b"")
        restore_sharing(window)
        acknowledge(tx)
        picture()
        # Stall the receiver mid-file. Sending must not buffer the entire file
        # or block the viewer's local cancel button.
        source = folder / "one file.bin"
        with source.open("wb") as stream:
            stream.truncate(64 * 1024 * 1024)
        paste(True)
        tx, _ = message(2)
        message(100)
        message(101)
        assert message(102)[0] == tx
        assert message(102)[0] == tx
        assert packet(10) == pack(">BB4H", 3, 0, 0, 0, 1, 1)
        # Omit this one-pixel response. The warm-up must expire, and a
        # cancellation must still pass through the stalled connection.
        time.sleep(1.1)
        pixel = snapshot(window, "transfer-progress")
        x = width // 2 + round(219 * scale)
        y = height - round(64 * scale)
        assert pixel(x - round(22 * scale), y - round(10 * scale)) != bytes(3)
        busy = menu_items(window, "transfer", layout=True)
        assert busy[:6] == [(69, False), (70, True), (64, True), (None, False),
                            (None, False), (71, True)], busy
        mouse(window, x, y)
        while True:
            cmd, current, data = file_packet()
            assert current == tx
            if cmd == 5:
                break
            assert cmd == 102 and len(data) == 32772
        picture()
        source.write_bytes(bytes(range(256)))

        # Post a WM_DROPFILES from the fixture instead of returning clipboard paths.
        assert user.SetPropW(window, "CorgiDeskTestDrop", 1)
        paste(True, shortcut=(408, "~/Desktop"))
        assert not user.GetPropW(window, "CorgiDeskTestDrop")
        tx = receive("one file.bin", "~/Desktop")
        picture()
        acknowledge(tx)
        second = receive("文件.txt", "~/Desktop")
        assert second != tx
        acknowledge(second)
        picture()

        # A single confirmation covers both roots, with one user-chosen parent on the Mac.
        assert user.SetPropW(window, "CorgiDeskTestFolder", 1)
        target = "/Users/test/项目 A"
        tree = folder / "资料"
        leaf = tree / "中文" / "零.txt"
        leaf.unlink()
        menu_items(window, "transfer", select=65)
        dialog = transfer_dialog(window)
        hint = value_of(user.GetDlgItem(dialog, 405))
        assert "修改时间" not in hint and "modification" not in hint
        assert "资料\\中文" not in value_of(user.GetDlgItem(dialog, 402))
        send(user.GetDlgItem(dialog, 2), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))
        leaf.touch()
        # The first and last nonempty subfolders and a parent with only
        # subdirectories need a warning. Empty folders and the root do not.
        (tree / "a-first" / "inner" / "empty").mkdir(parents=True)
        (tree / "empty").mkdir()
        menu_items(window, "transfer", select=65)
        dialog = transfer_dialog(window)
        paths = value_of(user.GetDlgItem(dialog, 402))
        assert "empty" not in paths
        for name in (r"资料\a-first", r"资料\a-first\inner", r"资料\中文"):
            assert any(line.endswith(name) for line in paths.splitlines()), paths
        hint = value_of(user.GetDlgItem(dialog, 405))
        assert "3 个子目录" in hint or "3 subfolders" in hint, hint
        snapshot(dialog, "review-dates")
        send(user.GetDlgItem(dialog, 2), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))
        picture()  # No data from either cancelled folder review.
        (tree / "a-first" / "inner" / "empty").rmdir()
        (tree / "a-first" / "inner").rmdir()
        (tree / "a-first").rmdir()
        (tree / "empty").rmdir()
        # A large list must remain readable without truncating the last path.
        for index in range(150):
            (tree / (f"{index:03d}-" + "x" * 116) / "empty").mkdir(parents=True)
        menu_items(window, "transfer", select=65)
        dialog = transfer_dialog(window)
        next_page = user.GetDlgItem(dialog, 412)
        assert next_page and user.IsWindowVisible(next_page)
        listing = user.GetDlgItem(dialog, 402)
        first = value_of(listing)
        assert "资料\\000-" in first
        send(next_page, 0xf5, 0, 0)
        assert "资料\\149-" in value_of(listing)
        send(user.GetDlgItem(dialog, 411), 0xf5, 0, 0)
        assert value_of(listing) == first
        send(user.GetDlgItem(dialog, 2), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))
        for index in range(150):
            dated = tree / (f"{index:03d}-" + "x" * 116)
            (dated / "empty").rmdir()
            dated.rmdir()
        picture()  # End the paged review with a known live screen.
        paste(True, target)
        first = receive("one file.bin", target)
        # No other traffic while the Mac considers this item. A five-second
        # idle probe may precede the next file and must get its own reply.
        assert packet(10) == pack(">BB4H", 3, 0, 0, 0, 1, 1)
        picture()
        pending = snapshot(window, "transfer-waiting")
        blue, _, red = pending(width // 2, height - round(38 * scale))
        assert red > blue, "A full progress bar must still indicate that the Mac has not confirmed"
        acknowledge(first)
        tx, destination = message(2)
        assert tx != first
        assert destination.endswith(target.encode() + b"\0")
        assert message(100) == (tx, pack(">II5QI", 0, 0, 0, 0, 1, 0, 2, 0))
        for kind, name, depth in [(2, "资料", 0), (2, "中文", 1), (1, "零.txt", 2)]:
            current, header = message(101)
            assert current == tx and header[0] == kind and header[92:94] == pack(">H", depth)
            assert header[104:-1].decode() == name
        assert message(104) == (tx, bytes(4))
        acknowledge(tx)
        picture()
        wait_for(lambda: snapshot(window, None)(*meter) == idle)
        time.sleep(.2)
        completed = snapshot(window, "transfer-confirmed")
        # The peer paints black. The check mark appears only after the last receipt.
        def has_check(pixel):
            for y in range(height - round(59 * scale), height - round(33 * scale)):
                for x in range(width // 2 - round(355 * scale), width // 2):
                    blue, green, red = pixel(x, y)
                    if green > max(blue, red) + 20:
                        return True
            return False

        assert not has_check(pending) and has_check(completed)
        menu_items(window, "transfer", select=65)
        browse(transfer_dialog(window))
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 101)))
    confirm_retry_exit(window)
    assert proc.wait(timeout=5) == 0
    assert (folder / "CorgiDesk" / "installed").read_text() == "verified"


if __name__ == "__main__":
    if Path(sys.argv[1]).name.lower() != "clipboard_fixture.exe":
        raise RuntimeError("This test requires the memory clipboard fixture")
    with closing(listener()) as server, tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        (root / "one file.bin").write_bytes(bytes(range(256)))
        (root / "文件.txt").write_bytes("测试".encode())
        (root / "资料" / "中文").mkdir(parents=True)
        (root / "资料" / "中文" / "零.txt").touch()
        proc = launch_viewer(sys.argv[1], quiet_environment(folder))
        try:
            exercise(proc, server, root)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
