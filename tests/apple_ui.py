"""End-to-end encrypted Apple desktop, scaling and clipboard UI with a local fixture."""
from contextlib import closing
import ctypes as c
from ctypes import wintypes as w
from struct import pack
import sys
import tempfile
import time

from ui_viewer import launch_viewer
from apple_desktop import adaptive, counted, layout, pushing, repeat, setup
from apple_records import Records
from loopback import handshake, listener, read, rect, update
from ui_smoke import (fill, find_viewer, home_click, menu_items, open_settings, quiet_environment, send,
                      paint_controls, size, snapshot, system_dark, user, value_of, wait_for,
                      wait_for_desktop)


class MemoryCounters(c.Structure):
    _fields_ = [("size", w.DWORD), ("faults", w.DWORD), ("counters", c.c_size_t * 8),
                ("private_bytes", c.c_size_t)]


def check_redirected_paint(proc, window, conn):
    """Alternate window snapshots and real paints, without writing the samples to disk."""
    kernel = c.WinDLL("kernel32", use_last_error=True)
    kernel.OpenProcess.restype = w.HANDLE
    kernel.K32GetProcessMemoryInfo.argtypes = (w.HANDLE, c.POINTER(MemoryCounters), w.DWORD)
    kernel.CloseHandle.argtypes = (w.HANDLE,)
    width, height = size(window)

    def private_bytes():
        stats = MemoryCounters(size=c.sizeof(MemoryCounters))
        assert kernel.K32GetProcessMemoryInfo(process, c.byref(stats), stats.size)
        return stats.private_bytes

    process = kernel.OpenProcess(0x1000, False, proc.pid)  # Query only our viewer.
    assert process
    try:
        # Keep the synthetic peer active on slower displays. A cached image
        # from a previous paint must not pass the next block of samples.
        for block in range(7):
            color = bytes([255 if block % 2 else 0]) * 3
            conn.sendall(update(rect(608, 264, 64, 192, 0, (color + b"\0") * (64 * 192))))
            wait_for(lambda: snapshot(window, None)(width // 2, height // 2) == color)
            for _ in range(16):
                assert snapshot(window, None)(width // 2, height // 2) == color
                paint_controls(window)
            if block == 0:
                baseline = private_bytes()  # Let graphics caches warm up.
        growth = private_bytes() - baseline
        assert growth < 128 * 1024 * 1024, f"Repeated window captures grew by {growth} bytes"
    finally:
        kernel.CloseHandle(process)


def exercise(proc, server):
    window = wait_for(lambda: find_viewer(proc.pid))
    field = lambda index: user.GetDlgItem(window, index)
    wait_for(lambda: field(101))
    time.sleep(0.12)
    dpi = user.GetDpiForWindow(window) / 96
    home_click(window, "customize")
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
        check_redirected_paint(proc, window, conn)
        menu_items(window, "app", select=502 if system_dark() else 503)
        time.sleep(0.2)
        other = snapshot(window, "apple-alternate")
        assert (other(8, 8)[2] < 100) != system_dark()
        for x in (width // 8, width // 2, width * 7 // 8):
            assert other(x, height // 2) == pixel(x, height // 2), "Do not recolor the remote Mac"
        picture = menu_items(window, "quality", dark=not system_dark())
        assert {1, 2}.issubset(picture) and not picture.intersection(range(60, 66))
        # The connected Mac offers encrypted sharing. Only the explanatory
        # line is disabled, and sharing never selects clipboard input itself.
        assert menu_items(window, "ime", layout=True) == [(8, True), (9, True), (10, True), (0, False)]
        assert menu_items(window, "ime", checked=True) == {9}
        app = menu_items(window, "app")
        assert {507, 508, 509, 510} <= app and app.isdisjoint({504, 505, 506})
        assert {511, 512, 513} <= menu_items(window, "session_help")
        images = menu_items(window, "transfer", layout=True)
        assert images[:6] == [(69, False), (70, True), (None, False), (None, False),
                              (None, True), (71, True)], images
        assert menu_items(window, "transfer", branch=4) == {60, 61}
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
