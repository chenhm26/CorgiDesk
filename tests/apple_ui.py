"""End-to-end encrypted Apple desktop, scaling and clipboard UI with a local fixture."""
from contextlib import closing
from struct import pack
import sys
import tempfile
import time

from ui_viewer import launch_viewer
from apple_desktop import adaptive, counted, layout, pushing, repeat, setup
from apple_records import Records
from loopback import handshake, listener, read, rect, update
from ui_smoke import (fill, find_viewer, home_click, menu_items, open_settings, quiet_environment, send,
                      mouse, size, snapshot, system_dark, toolbar_point, user, value_of, wait_for,
                      wait_for_desktop)


def exercise(proc, server):
    window = wait_for(lambda: find_viewer(proc.pid))
    field = lambda index: user.GetDlgItem(window, index)
    wait_for(lambda: field(101))
    time.sleep(0.12)
    dpi = user.GetDpiForWindow(window) / 96
    home_click(window, "bandwidth")
    home_click(window, "clipboard")
    fill(field(101), "127.0.0.1:" + str(server.getsockname()[1]))
    fill(field(102), "fixture")
    fill(field(103), "test")
    send(window, 0x111, 1, 0)
    with closing(server.accept()[0]) as peer:
        conn = Records(peer)
        assert handshake(peer, "mac", 1920, 1080, commands={8, 9, 10, 16, 18, 23, 31, 33}, channel=conn)
        assert setup(conn, "controls")
        conn.sendall(layout(1920, 1080, 1))
        assert read(conn, 10) == pack(">Bxd", 8, 2 / 3)
        assert read(conn, 16) == pushing(1920, 1080)
        conn.sendall(layout(1280, 720, 2 / 3))
        assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, 1280, 720)
        assert read(conn, 16) == pushing(1280, 720)
        # All 14,400 tiles are white. A second update draws a black area.
        commands = repeat(0, 160 * 90)
        conn.sendall(update(rect(0, 0, 0, 0, 1011, counted(b"\x02" + bytes([1]) * 128)),
                            rect(0, 0, 1280, 720, 1011, counted(adaptive(commands)))))
        wait_for_desktop(window)
        conn.sendall(update(rect(320, 0, 640, 720, 1011,
                                  counted(adaptive(repeat(4, 7200), "01" * 7200)))))
        time.sleep(1.2)
        width, height = size(window)
        pixel = snapshot(window, "apple-viewer")
        assert pixel(width // 2, height // 2) == bytes(3)
        assert pixel(width * 3 // 8, height // 2) == bytes(3)
        assert pixel(width // 4 - round(20 * dpi), height // 2) == bytes([255]) * 3
        assert (pixel(8, 8)[2] < 100) == system_dark()
        mouse(window, *toolbar_point(window, "theme"))
        time.sleep(0.2)
        other = snapshot(window, "apple-alternate")
        assert (other(8, 8)[2] < 100) != system_dark()
        for x in (width // 8, width // 2, width * 7 // 8):
            assert other(x, height // 2) == pixel(x, height // 2), "Do not recolor the remote Mac"
        picture = menu_items(window, "mac", dark=not system_dark())
        assert {1, 2, 3, 5}.issubset(picture) and not picture.intersection(range(60, 66))
        assert 8 in picture and 9 not in picture, picture
        assert menu_items(window, "transfer") == {60, 61}, "This Mac offers images but no files"
        dialog = open_settings(window)
        item = lambda index: user.GetDlgItem(dialog, index)
        assert send(item(211), 0xf0, 0, 0) == 1
        status = value_of(item(212))
        assert "已加密" in status or "is encrypted" in status, status
        assert "传输" in status or "Transfer" in status, status
        time.sleep(0.3)
        snapshot(dialog, "apple-clipboard")
        send(item(2), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))
    wait_for(lambda: user.IsWindowVisible(field(101)))
    time.sleep(0.15)
    assert snapshot(window, "after-theme")(8, 8) == other(8, 8)
    send(window, 0x10, 0, 0)
    assert proc.wait(timeout=4) == 0


if __name__ == "__main__":
    with closing(listener()) as server, tempfile.TemporaryDirectory() as folder:
        proc = launch_viewer(sys.argv[1], quiet_environment(folder))
        try:
            exercise(proc, server)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
