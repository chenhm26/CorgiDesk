"""Time paced synthetic screen changes and check the viewer's final rendered pixels."""
from contextlib import closing
import socket
import sys
import tempfile
import time

from ui_viewer import launch_viewer
from loopback import events, listener, secure_desktop, update
from ui_smoke import (BAR_HEIGHT, desktop, fill, find_viewer, lossless, quiet_environment, send, size,
                      snapshot, user, wait_for, wait_for_desktop)


def patch(i):
    # 1024 x 512 scrolling rows (12.6 million changed pixels/s at 24 Hz).
    color = bytes([208, 112, 32 + i, 0])
    line = color * 1024
    alt = bytes([91, 53, 28, 0]) * 1024
    body = b"".join(line if y == 256 or (y + i) % 32 < 25 else alt for y in range(512))
    return update(lossless(1408, 824, 1024, 512, body))


def run(process, server):
    hwnd = wait_for(lambda: find_viewer(process.pid))
    wait_for(lambda: user.GetDlgItem(hwnd, 101))
    fill(user.GetDlgItem(hwnd, 101), "127.0.0.1:" + str(server.getsockname()[1]))
    fill(user.GetDlgItem(hwnd, 102), "desktop")
    fill(user.GetDlgItem(hwnd, 103), "test")
    send(hwnd, 0x111, 1, 0)
    with closing(server.accept()[0]) as peer:
        peer.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        peer = secure_desktop(peer, "mac", 3840, 2160)
        peer.sendall(desktop())
        wait_for_desktop(hwnd)
        requests = (e for e in events(peer) if e[0] == "request")
        next(requests)
        count = 180
        messages = [patch(i) for i in range(count)]
        width, height = size(hwnd)
        top = round(BAR_HEIGHT * user.GetDpiForWindow(hwnd) / 96)
        start = time.perf_counter()
        for i, frame in enumerate(messages):
            remaining = start + i / 60 - time.perf_counter()
            if remaining > 0:
                time.sleep(remaining)
            peer.sendall(frame)
            next(requests)
        duration = time.perf_counter() - start
        print(f"4K / Apple Zlib, {count} x 1024x512 patches, {duration:.3f} s,"
              f" {sum(map(len, messages)) / 1024:.1f} KiB sent")
        time.sleep(0.09)
        pixels = snapshot(hwnd, "stream")
        center = pixels(width // 2, (height + top) // 2)
        assert center == bytes([208, 112, 32 + count - 1]), center
        assert pixels(width // 3, height // 3) == bytes.fromhex("ce6430")
        print("Last frame and unchanged area verified")
    send(hwnd, 0x10, 0, 0)
    assert process.wait(timeout=4) == 0


if __name__ == "__main__":
    with closing(listener()) as server, tempfile.TemporaryDirectory() as settings:
        proc = launch_viewer(sys.argv[1], quiet_environment(settings))
        try:
            run(proc, server)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
