"""Transfer history, permissions and retry against a synthetic Apple desktop."""
from contextlib import closing
import os
from pathlib import Path
from struct import pack, unpack
import sys
import tempfile
import time
import zlib

from apple_desktop import setup
from apple_records import Records
from loopback import handshake, listener, read, rect, update
from ui_smoke import (confirm_retry_exit, fill, find_viewer, home_click, key, menu_items, mouse, owned_dialog, quiet_environment,
                      send, size, snapshot, transfer_dialog, user, value_of, wait_for, wait_for_desktop, wait_for_keyboard)
from ui_viewer import launch_viewer


def field(data):
    return pack(">I", len(data)) + data


def button(dialog, control):
    handle = user.GetDlgItem(dialog, control)
    assert handle and user.IsWindowEnabled(handle) and user.IsWindowVisible(handle), control
    assert user.PostMessageW(handle, 0xf5, 0, 0)


def select(dialog, index):
    box = user.GetDlgItem(dialog, 901)
    assert send(box, 0x185, 0, -1) != -1  # LB_SETSEL
    assert send(box, 0x185, 1, index) != -1
    send(dialog, 0x111, 901 | (1 << 16), box)  # LBN_SELCHANGE
    return value_of(user.GetDlgItem(dialog, 402))


def exercise(proc, server, root):
    window = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(window, 101))
    time.sleep(0.12)
    fill(user.GetDlgItem(window, 101), "127.0.0.1:" + str(server.getsockname()[1]))
    assert user.SetPropW(window, "CorgiDeskTestFiles", 1)

    def connect(account="fixture"):
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 101)))
        fill(user.GetDlgItem(window, 102), account)
        fill(user.GetDlgItem(window, 103), "test")
        home_click(window, "clipboard")
        send(window, 0x111, 1, 0)
        peer = server.accept()[0]
        peer.settimeout(6)
        nonlocal conn
        conn = Records(peer, account.encode())
        assert handshake(peer, "mac", 16, 8, commands={18, 31, 33, 34}, channel=conn)
        assert setup(conn, "transfer")
        picture()
        wait_for_desktop(window)
        wait_for(lambda: user.GetWindowLongW(window, -20) & 0x10)
        return peer

    def packet(n):
        first = read(conn, 1)
        while first == b"\x05":
            read(conn, 5)
            first = read(conn, 1)
        return first + read(conn, n - 1)

    def picture():
        conn.send_record(update(rect(0, 0, 16, 8, 0, bytes(512))))
        assert packet(10) == pack(">BB4H", 3, 1, 0, 0, 16, 8)

    def message(expected):
        kind, n, version, cmd, tx = unpack(">HIHHI", packet(14))
        assert (kind, version, cmd) == (0x2200, 1, expected), (kind, cmd, expected)
        return tx, read(conn, n - 8)

    def record(cmd, tx, data=b""):
        return b"\x22\0" + field(pack(">HHI", 1, cmd, tx) + data)

    def upload(name):
        tx, path = message(2)
        assert path.endswith(b"~/Downloads\0")
        assert message(100)[0] == tx
        assert message(101)[1].endswith(name.encode() + b"\0")
        assert message(102)[1][4:] == (root / name).read_bytes()
        assert message(104)[0] == tx
        return tx

    def tasks():
        menu_items(window, "transfer", select=70)
        return owned_dialog(window, 901)

    def close(dialog):
        button(dialog, 2)
        wait_for(lambda: not user.IsWindow(dialog))

    def skip_conflict():
        conflict = owned_dialog(window, 701)
        button(conflict, 701)
        wait_for(lambda: not user.IsWindow(conflict))
        review = transfer_dialog(window)
        assert not user.GetDlgItem(review, 701), "Skipping must not reserve the proposed second name"
        return review

    def finder(path_text):
        for down, symbol in [(1, 0xffeb), (1, 0xffe7), (1, 99), (0, 99), (0, 0xffe7), (0, 0xffeb)]:
            assert packet(8) == pack(">BBxxI", 4, down, symbol)
        op, number = unpack(">II", packet(8))
        assert op == 0x0b000000
        raw = pack(">I", 1) + field(b"public.utf8-plain-text") + bytes(8) + field(path_text.encode())
        conn.send_record(pack(">III", 0x1f000000, number, len(raw)) + field(zlib.compress(raw)))

    conn = None
    one, two = "one file.bin", "文件.txt"
    with closing(connect()):
        assert {69, 70} <= menu_items(window, "transfer")
        menu_items(window, "transfer", select=65)
        review = transfer_dialog(window)
        assert not user.IsWindowVisible(user.GetDlgItem(review, 413))
        button(review, 1)
        conn.send_record(record(200, upload(one), b"\0\0"))
        upload(two)  # disconnect before receipt
    with closing(connect("another")):
        dialog = tasks()
        select(dialog, 1)
        assert not user.IsWindowEnabled(user.GetDlgItem(dialog, 908))
        assert not user.IsWindowEnabled(user.GetDlgItem(dialog, 1))
        close(dialog)
        picture()
    with closing(connect()):
        dialog = tasks()
        assert one in select(dialog, 0)
        assert not user.IsWindowEnabled(user.GetDlgItem(dialog, 1))
        assert two in select(dialog, 1)
        assert not user.IsWindowEnabled(user.GetDlgItem(dialog, 1))
        snapshot(dialog, "tasks-check")
        button(dialog, 908)
        wait_for(lambda: user.IsWindowEnabled(user.GetDlgItem(dialog, 1)))
        button(dialog, 1)
        wait_for(lambda: not user.IsWindow(dialog))
        review = transfer_dialog(window)
        assert value_of(user.GetDlgItem(review, 402)).splitlines() == [str(root / two)]
        button(review, 1)
        conn.send_record(record(200, upload(two), b"\0\0"))
        picture()
        dialog = tasks()
        assert two in select(dialog, 1) and not user.IsWindowEnabled(user.GetDlgItem(dialog, 1))
        close(dialog)

        # Cancel a queued item without resending the first, then refuse a changed source.
        menu_items(window, "transfer", select=65)
        button(transfer_dialog(window), 1)
        tx = upload(one)
        dialog = tasks()
        select(dialog, 1)
        button(dialog, 904)
        wait_for(lambda: not user.IsWindow(dialog))
        conn.send_record(record(200, tx, b"\0\0"))
        picture()
        menu_items(window, "transfer", select=65)
        button(transfer_dialog(window), 1)
        tx = upload(one)
        menu_items(window, "transfer", select=64)
        assert message(5)[0] == tx

        def replace_content(path, data):
            info = path.stat()
            path.write_bytes(data)
            os.utime(path, ns=(info.st_atime_ns, info.st_mtime_ns))

        source = root / two
        original_size = source.stat().st_size
        for data in (b"modified", b"x" * original_size):
            replace_content(source, data)
            dialog = tasks()
            select(dialog, 1)
            button(dialog, 1)
            wait_for(lambda: not user.IsWindow(dialog))
            wait_for(lambda: 69 in menu_items(window, "transfer"))
            picture()

        # macOS creates a file as soon as it sees record 101. If the first
        # block changed after review, cancel before even disclosing its name.
        menu_items(window, "transfer", select=65)
        button(transfer_dialog(window), 1)
        tx = upload(one)
        replace_content(source, b"y" * source.stat().st_size)
        conn.send_record(record(200, tx, b"\0\0"))
        tx, _ = message(2)
        assert message(100)[0] == tx
        assert message(5)[0] == tx
        picture()

        # The first verified block is reused, but later blocks still need
        # their own checks. Only the unchanged prefix may reach the peer.
        original = source.read_bytes()
        prefix = bytes(range(256)) * 1024
        source.write_bytes(prefix + b"a")
        menu_items(window, "transfer", select=65)
        button(transfer_dialog(window), 1)
        tx = upload(one)
        replace_content(source, prefix + b"b")
        conn.send_record(record(200, tx, b"\0\0"))
        tx, _ = message(2)
        assert message(100)[0] == tx
        assert message(101)[1].endswith(two.encode() + b"\0")
        for offset in range(0, len(prefix), 32768):
            assert message(102) == (tx, field(prefix[offset:offset + 32768]))
        assert message(5)[0] == tx
        picture()
        source.write_bytes(original)

        # Download only to a local folder, avoid overwrite and leave an interrupted item retryable.
        local = root / "save"
        local.mkdir()
        (local / two).write_bytes(b"original")
        paths = ["/Users/test/" + two, "/Users/test/十二月报表", "/Users/test/waiting.bin"]

        def select_for_download(selection, path_text=None):
            menu_items(window, "transfer", select=69)
            dialog = owned_dialog(window, 953)
            title = value_of(user.GetDlgItem(dialog, 962))
            assert "访达已选项目" in title or "Finder selection" in title, title
            fill(user.GetDlgItem(dialog, 953), str(local))
            button(dialog, 958)
            finder("\n".join(selection) if path_text is None else path_text)
            dialog = owned_dialog(window, 953)
            assert value_of(user.GetDlgItem(dialog, 962)) == title
            assert value_of(user.GetDlgItem(dialog, 952)).splitlines() == selection
            return dialog

        dialog = select_for_download(paths)
        snapshot(dialog, "file-manager")
        button(dialog, 959)
        conflict = owned_dialog(window, 701)
        button(conflict, 1)  # keep both
        wait_for(lambda: not user.IsWindow(conflict))
        review = transfer_dialog(window)
        assert str(local / "文件 (2).txt") in value_of(user.GetDlgItem(review, 402))
        switch = user.GetDlgItem(review, 413)
        assert switch and user.IsWindowVisible(switch) and not send(switch, 0xf0, 0, 0)
        for page in (411, 412):
            assert not user.IsWindowVisible(user.GetDlgItem(review, page)), "Unexpected empty paging button"
        hint = value_of(user.GetDlgItem(review, 414))
        assert "从头" in hint or "from scratch" in hint, hint
        button(review, 413)
        wait_for(lambda: send(switch, 0xf0, 0, 0))
        snapshot(review, "stop-on-input")
        button(review, 1)

        def download(path):
            tx, request = message(1)
            assert request.endswith(path.encode() + b"\0")
            name = path.split("/")[-1].encode()
            if path == paths[1]:
                def header(label, depth, size=0):
                    return pack(">B41xQ40xHHHIHH", 1 if size else 2, size, 0 if size else 16,
                                depth, 0o100644 if size else 0o40755, 126, len(label), 0) + label + b"\0"
                summary = pack(">II5QI", 0, 0, 100, 100, 1, 0, 2, 0)
                conn.send_record(record(100, tx, summary) + record(101, tx, header(name, 0)) +
                                 record(101, tx, header(b"empty", 1)) + record(101, tx, header(b".data", 1, 100)) +
                                 record(102, tx, field(bytes(99))))
                return tx
            summary = pack(">II5QI", 1, 0, 0, 0, 1, 0, 0, 0)
            info = pack(">B41xQ44xHIHH", 1, 0, 0o100644, 126, len(name), 0) + name + b"\0"
            conn.send_record(record(100, tx, summary) + record(101, tx, info))
            return tx

        conn.send_record(record(104, download(paths[0])))
        tx = download(paths[1])
        wait_for(lambda: list(local.glob("*.part")))
        width, height = size(window)
        send(window, 0x200, 0, (height // 2 << 16) | (width // 2))
        picture()  # Passive motion must not cancel or send the next request.
        wait_for_keyboard(window)
        key(window, ord("A"))
        assert message(5) == (tx, b"")
        assert packet(16) == b"".join(pack(">BBxxI", 4, down, 97) for down in (1, 0))
        # Late data must neither commit the interrupted folder nor advance the batch.
        conn.send_record(record(102, tx, field(b"x")) + record(104, tx))
        picture()
        wait_for(lambda: not list(local.glob("*.part")))
        assert (local / two).read_bytes() == b"original"
        assert (local / "文件 (2).txt").read_bytes() == b""
        assert not (local / "十二月报表").exists() and not (local / "waiting.bin").exists()
        dialog = tasks()
        summary = value_of(user.GetDlgItem(dialog, 401))
        assert "剩余 2" in summary or "Remaining 2" in summary, summary
        assert "waiting.bin" in select(dialog, 2) and user.IsWindowEnabled(user.GetDlgItem(dialog, 1))
        details = select(dialog, 1)
        assert "操作 Mac" in details or "input" in details, details
        # A retry without focus cannot copy paths. A different selection cannot start a transfer.
        assert user.SetPropW(window, "CorgiDeskTestInactive", 1)
        button(dialog, 1)
        wait_for(lambda: not user.IsWindow(dialog))
        picture()
        assert user.RemovePropW(window, "CorgiDeskTestInactive")
        dialog = tasks()
        select(dialog, 1)
        button(dialog, 1)
        finder(paths[2])
        picture()

        def retry_folder():
            dialog = tasks()
            details = select(dialog, 1)
            for path in leftovers:
                assert str(path) in details, "Missing staging path before retry"
            button(dialog, 1)
            finder(paths[1])
            review = transfer_dialog(window)
            assert not send(user.GetDlgItem(review, 413), 0xf0, 0, 0)
            button(review, 1)
            return download(paths[1])

        # A file created by another program prevents cleanup. Each failed
        # attempt must stay visible even when a later attempt succeeds.
        leftovers = []
        for attempt in range(2):
            tx = retry_folder()
            staging = wait_for(lambda: next((p for p in local.glob("*.part") if (p / "empty").is_dir()), None))
            if not attempt:
                # The opt-in is per confirmation. The default keeps receiving during input.
                wait_for_keyboard(window)
                key(window, ord("B"))
                assert packet(16) == b"".join(pack(">BBxxI", 4, down, 98) for down in (1, 0))
                picture()
            (staging / "external.txt").write_bytes(b"keep")
            menu_items(window, "transfer", select=64)
            assert message(5)[0] == tx
            wait_for(lambda: not (staging / "empty").exists())
            leftovers.append(staging)

        tx = retry_folder()
        conn.send_record(record(102, tx, field(b"x")) + record(104, tx))
        wait_for(lambda: (local / "十二月报表" / "empty").is_dir())
        assert (local / "十二月报表" / ".data").read_bytes() == bytes(99) + b"x"
        assert len(list(local.iterdir())) == 3 + len(leftovers)
        dialog = tasks()
        details = select(dialog, 1)
        assert not user.IsWindowEnabled(user.GetDlgItem(dialog, 1))
        for path in leftovers:
            assert str(path) in details, "Missing staging path after success"
            assert (path / "external.txt").read_bytes() == b"keep"
        button(dialog, 906)
        wait_for(lambda: not user.IsWindow(dialog))
        assert all(path.exists() for path in leftovers)
        picture()

        (local / "a.txt").write_bytes(b"original")
        numbered = "/Users/test/a (2).txt"
        # Finder puts quoted and unquoted absolute paths on the same line.
        button(select_for_download(["/Users/test/a.txt", numbered], f"/Users/test/a.txt '{numbered}'"), 959)
        review = skip_conflict()
        assert str(local / "a (2).txt") in value_of(user.GetDlgItem(review, 402))
        button(review, 1)
        conn.send_record(record(104, download(numbered)))
        wait_for(lambda: (local / "a (2).txt").exists())
        assert (local / "a.txt").read_bytes() == b"original"
        picture()
        time.sleep(.25)
        snapshot(window, "tasks-skipped")
        opened = "CorgiDeskTestOpenedFolder"
        assert not user.GetPropW(window, opened), "A download must never launch Explorer automatically"
        scale = user.GetDpiForWindow(window) / 96
        mouse(window, width // 2 + round(195 * scale), height - round(53 * scale))
        assert user.GetPropW(window, opened) == 1, "Open only the final local parent directory"
        picture()  # A local button must not send a mouse click to the Mac.
        dialog = tasks()
        summary = value_of(user.GetDlgItem(dialog, 401))
        assert "剩余 0" in summary or "Remaining 0" in summary, summary
        assert "已跳过 1" in summary or "Skipped 1" in summary, summary
        assert "a (2).txt" in select(dialog, 1)
        assert value_of(user.GetDlgItem(dialog, 907)) in ("打开所在文件夹", "Open folder")
        button(dialog, 907)
        wait_for(lambda: user.GetPropW(window, opened) == 2)

        # By default typing during a download sends the key immediately, completes
        # the current item and leaves a short gap before requesting the next one.
        pair = ["/Users/test/first.txt", "/Users/test/second.txt"]
        button(select_for_download(pair), 959)
        button(transfer_dialog(window), 1)
        tx = download(pair[0])
        wait_for_keyboard(window)
        started = time.monotonic()
        key(window, ord("C"))
        assert packet(16) == b"".join(pack(">BBxxI", 4, down, 99) for down in (1, 0))
        conn.send_record(record(104, tx))
        tx = download(pair[1])
        assert .08 <= time.monotonic() - started < 3
        conn.send_record(record(104, tx))
        wait_for(lambda: all((local / Path(path).name).exists() for path in pair))
        picture()
        assert user.GetPropW(window, opened) == 2
        snapshot(window, "tasks-complete")

        # Duplicate basenames from different Windows folders need an explicit decision too.
        (root / "sub").mkdir()
        (root / "sub" / one).write_bytes(b"second")
        assert user.SetPropW(window, "CorgiDeskTestDuplicate", 1)
        menu_items(window, "transfer", select=65)
        conflict = owned_dialog(window, 701)
        button(conflict, 1)
        wait_for(lambda: not user.IsWindow(conflict))
        review = transfer_dialog(window)
        assert "one file (2).bin" in value_of(user.GetDlgItem(review, 402))
        button(review, 1)
        conn.send_record(record(200, upload(one), b"\0\0"))
        tx, _ = message(2)
        message(100)
        assert message(101)[1].endswith(b"one file (2).bin\0")
        assert message(102)[1][4:] == b"second"
        assert message(104)[0] == tx
        conn.send_record(record(200, tx, b"\0\0"))
        picture()

        # The third file owns the unused name offered for the skipped second file.
        numbered = "one file (2).bin"
        (root / numbered).write_bytes(b"third")
        assert user.SetPropW(window, "CorgiDeskTestNumbered", 1)
        menu_items(window, "transfer", select=65)
        button(skip_conflict(), 1)
        conn.send_record(record(200, upload(one), b"\0\0"))
        conn.send_record(record(200, upload(numbered), b"\0\0"))
        picture()
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 101)))
    confirm_retry_exit(window)
    assert proc.wait(timeout=5) == 0


if __name__ == "__main__":
    assert Path(sys.argv[1]).name.lower() == "clipboard_fixture.exe"
    with closing(listener()) as server, tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        (root / "one file.bin").write_bytes(bytes(range(256)))
        (root / "文件.txt").write_bytes("测试".encode())
        proc = launch_viewer(sys.argv[1], quiet_environment(folder))
        try:
            exercise(proc, server, root)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
