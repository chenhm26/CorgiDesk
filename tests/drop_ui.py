"""Mac drop-at-point negotiation. Local fixture files stay private until confirmed."""
from contextlib import closing
from pathlib import Path
from struct import pack, unpack
from tempfile import TemporaryDirectory
import sys
import time
import zlib

from apple_desktop import counted, display_layout, setup
from apple_records import Records, aes
from loopback import handshake, listener, read, rect, update
from paste_ui import control
from ui_smoke import (fill, find_viewer, home_click, key, menu_items, quiet_environment,
                      restore_sharing, send, size, snapshot, transfer_dialog, user, value_of,
                      wait_for, wait_for_desktop, wait_for_keyboard)
from ui_viewer import launch_viewer


def exercise(proc, server, folder):
    window = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(window, 101))
    time.sleep(.12)
    home_click(window, "clipboard")
    fill(user.GetDlgItem(window, 101), "127.0.0.1:" + str(server.getsockname()[1]))
    fill(user.GetDlgItem(window, 102), "fixture")
    fill(user.GetDlgItem(window, 103), "test")
    send(window, 0x111, 1, 0)
    with closing(server.accept()[0]) as peer:
        peer.settimeout(8)
        conn = Records(peer)
        assert handshake(peer, "mac", 16, 8, commands={16, 18, 31, 32, 33, 34}, channel=conn)
        assert setup(conn, "transfer")

        def packet(length):
            first = read(conn, 1)
            while first == b"\x05":  # passive pointer movement
                assert read(conn, 5)[0] == 0
                first = read(conn, 1)
            return first + read(conn, length - 1)

        def picture(*extra):
            conn.send_record(update(*extra, rect(0, 0, 16, 8, 0, bytes(512))))
            request = packet(10)
            assert request == pack(">BB4H", 3, 1, 0, 0, 16, 8), request.hex()

        picture(display_layout(14, 16, 8, .5, (32, 16), 1))
        wait_for_desktop(window)
        wait_for_keyboard(window)
        assert user.SetPropW(window, "CorgiDeskTestFiles", 1)
        width, height = size(window)
        dpi = user.GetDpiForWindow(window) / 96
        top = int((98 if width < round(940 * dpi) else 54) * dpi + .5)
        factor = min(width / 16, (height - top) / 8)
        left = (width - round(16 * factor)) // 2
        edge = top + (height - top - round(8 * factor)) // 2

        def shell_drop(x, y):
            for prop, value in (("Drop", 1), ("DropX", x), ("DropY", y)):
                assert user.SetPropW(window, "CorgiDeskTest" + prop, value)
            menu_items(window, "transfer", select=65)
            wait_for(lambda: not user.GetPropW(window, "CorgiDeskTestDrop"))

        def probe():
            shell_drop(left + round(11.5 * factor), edge + round(3.5 * factor))

            def pointer(flags, mask):
                data = packet(18)
                assert data[:2] == bytes([16, flags]), data.hex()
                point = aes(conn.key, data[2:], decrypt=True)[10:]
                assert point == pack(">BBHH", 255, mask, 22, 6), point.hex()

            pointer(0, 0)
            kind, token, raw, length = unpack(">IIII", packet(16))
            assert kind == 0x20000000 and token and 0 < length < 256
            flavors = zlib.decompress(read(conn, length))
            assert raw == len(flavors)
            assert flavors == (pack(">I", 1) + counted(b"public.file-url") + pack(">II", 0, 1) +
                               counted(b"com.apple.ostype") + counted(b"furl") +
                               counted(b"file:///CorgiDesk/0/Item"))
            pointer(3, 1)
            pointer(3, 0)
            return token

        def respond(token, path):
            conn.sendall(pack(">II", 0x1e000000, token) + counted(path.encode()))

        def review(expected, accept=False):
            dialog = transfer_dialog(window)
            path = user.GetDlgItem(dialog, 403)
            assert value_of(path) == expected, value_of(path)
            assert send(dialog, 0x400, 0, 0) & 0xffff == 2
            if expected:
                snapshot(dialog, "drop-review")
            else:
                assert not user.IsWindowEnabled(user.GetDlgItem(dialog, 1))
                snapshot(dialog, "drop-unconfirmed")
                send(user.GetDlgItem(dialog, 408), 0xf5, 0, 0)
                assert value_of(path) == "~/Desktop"
            picture()  # Nothing, including a filename, was queued for upload.
            send(user.GetDlgItem(dialog, 1 if accept else 2), 0xf5, 0, 0)
            wait_for(lambda: not user.IsWindow(dialog) and user.IsWindowEnabled(window))

        shell_drop(12, 10)  # toolbar
        picture()
        if edge > top + 1 or left > 1:
            shell_drop(1, top + 1)  # letterbox
            picture()
        target = "/Users/demo/资料/项目 A"
        first = probe()
        # A paste while waiting for the Mac folder must neither read the image
        # nor steal the pending drop's response.
        assert user.RemovePropW(window, "CorgiDeskTestFiles")
        assert user.SetPropW(window, "CorgiDeskTestImage", 1)
        control(window, "V")
        for down in (1, 0):
            assert packet(8) == pack(">BBxxI", 4, down, 0xffeb)
        assert not user.GetPropW(window, "CorgiDeskTestImageRead")
        assert user.RemovePropW(window, "CorgiDeskTestImage")
        assert user.SetPropW(window, "CorgiDeskTestFiles", 1)
        respond(first + 9, "/Users/demo/Wrong")
        respond(first, target + "/")
        review(target)
        picture()
        second = probe()
        assert first != second
        respond(first, "/Users/demo/Stale")
        respond(second, "/Users/demo/../Private")
        review("")
        late = probe()
        review("")  # Timeout. Do not assume Downloads.
        respond(late, "/Users/demo/Late")
        picture()
        cancelled = probe()
        key(window, 0x79)  # Switching to view-only revokes an outstanding drop.
        assert not user.GetWindowLongW(window, -20) & 0x10
        respond(cancelled, target)
        picture()
        key(window, 0x79)
        restore_sharing(window)
        assert user.SetPropW(window, "CorgiDeskTestDropInactive", 1)
        respond(probe(), target)
        assert user.RemovePropW(window, "CorgiDeskTestSourceActive")
        review(target, True)

        def message(expected):
            kind, n, version, cmd, tx = unpack(">HIHHI", packet(14))
            assert (kind, version, cmd) == (0x2200, 1, expected)
            return tx, read(conn, n - 8)

        for name in ("one file.bin", "文件.txt"):
            tx, destination = message(2)
            assert destination.endswith(target.encode() + b"\0")
            assert message(100)[0] == tx
            assert message(101)[1].endswith(name.encode() + b"\0")
            assert message(102)[1][4:] == (folder / name).read_bytes()
            assert message(104) == (tx, bytes(4))
            conn.sendall(pack(">HIHHIH", 0x2200, 10, 1, 200, tx, 0))
        picture()
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 101)))
    send(window, 0x10, 0, 0)
    assert proc.wait(timeout=5) == 0


if __name__ == "__main__":
    if Path(sys.argv[1]).name.lower() != "clipboard_fixture.exe":
        raise RuntimeError("This test requires the memory clipboard fixture")
    with closing(listener()) as server, TemporaryDirectory() as folder:
        root = Path(folder)
        (root / "one file.bin").write_bytes(bytes(range(128)))
        (root / "文件.txt").write_text("测试", encoding="utf-8")
        proc = launch_viewer(sys.argv[1], quiet_environment(folder))
        try:
            exercise(proc, server, root)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
