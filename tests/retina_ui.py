"""High Performance controls and debounced requests on an isolated desktop."""
from contextlib import closing
from struct import pack
import select
import socket
import sys
import tempfile
import time

from apple_desktop import layout, pushing, virtual_display
from apple_media import display_request, exercise
from loopback import read
from ui_smoke import (fill, find_viewer, home_click, key, menu_items, quiet_environment, send,
                      side_row, size, snapshot, user, wait_for, wait_for_desktop)
from ui_viewer import launch_viewer


def check(window, sock, rfb, present):
    wait_for_desktop(window)
    dpi = user.GetDpiForWindow(window) / 96
    side_row(window, "resolution", invoke=False)
    snapshot(window, "virtual-display-settings")
    key(window, 0x1b)
    assert menu_items(window, "resolution", checked=True) == {15}
    assert "2" in menu_items(window, "resolution", select=17)
    # Dragging the window through several sizes should make one request.
    for width in [980, 1020, 960]:
        assert user.SetWindowPos(window, None, 0, 0, round(width * dpi), round(680 * dpi), 0x16)
    w, h = size(window)
    logical = tuple(int(n / dpi + .5) & ~1 for n in [w, h - int(54 * dpi + .5)])
    assert display_request(rfb) == (logical[0] * 2, logical[1] * 2, *logical)
    assert user.SetWindowPos(window, None, 0, 0, round(1024 * dpi), round(710 * dpi), 0x16)
    assert not select.select([sock], [], [], .5)[0], "Second request while waiting for the Mac"
    # The Mac confirms its previous mode. Do not fight it or show a false 2x.
    rfb.sendall(layout(64, 48, 1))
    assert read(rfb, 20)[4:6] == b"\x20\x20"
    assert read(rfb, 16) == pushing(1, 1, 1000000)
    assert not select.select([sock], [], [], .6)[0], "Refused size was retried"
    assert 17 not in menu_items(window, "resolution", checked=True)
    menu_items(window, "resolution", select=16)
    send(window, 0x112, 0xf020, 0)  # SC_MINIMIZE before the timer fires
    wait_for(lambda: user.IsIconic(window))
    assert not select.select([sock], [], [], .5)[0], "Minimized window changed the Mac display"
    send(window, 0x112, 0xf120, 0)
    wait_for(lambda: not user.IsIconic(window))
    w, h, lw, lh = display_request(rfb)
    scale = 2 if dpi >= 1.5 else 1
    assert (w, h) == (lw * scale, lh * scale)
    assert not select.select([sock], [], [], 4.5)[0], "No layout must not cause a retry loop"
    snapshot(window, "retina-timeout")
    menu_items(window, "resolution", select=15)
    assert display_request(rfb) == (1600, 900, 1600, 900)
    present(1600, 900)
    cw, ch = size(window)
    wait_for(lambda: snapshot(window, None)(cw // 2, ch // 2)[0] > 130)
    # Fit 800 x 450 logical points below the compact two-row toolbar.
    sw, sh = round(800 * dpi), int(98 * dpi + .5) + int(450 * dpi + .5)
    assert user.SetWindowPos(window, None, 0, 0, sw, sh, 0x16)
    cw, ch = size(window)
    assert user.SetWindowPos(window, None, 0, 0, 2 * sw - cw, 2 * sh - ch, 0x16)
    assert menu_items(window, "resolution", checked=True) == {15}
    menu_items(window, "resolution", select=17)
    assert display_request(rfb) == (1600, 900, 800, 450)
    present(800, 450)
    # Wait for the blue frame to replace the resizing banner.
    def ready():
        blue, _, red = snapshot(window, None)(sw // 2, round((98 + 38) * dpi))
        return blue - red > 100

    wait_for(ready)
    assert menu_items(window, "resolution", checked=True) == {17}
    cw, ch = size(window)
    pixel = snapshot(window, None)
    band = {pixel(cw // 2 + x, ch - round(y * dpi)) for x in range(-48, 48) for y in range(41, 51)}
    assert len(band) <= 3, "A previous resize warning is still covering the restored picture"
    side_row(window, "resolution", invoke=False)
    snapshot(window, "retina-matched")
    key(window, 0x1b)
    assert not select.select([sock], [], [], .5)[0], "Opening settings must not resize the desktop"

    # After the 2x change, a cancelled composition stays local and the next
    # two commits must reach this same session exactly once.
    menu_items(window, "ime", select=8)
    assert 8 in menu_items(window, "ime", checked=True)
    for text in ("", "中", "文"):
        send(window, 0x10d, 0, 0)
        if text:
            send(window, 0x286, ord(text), 1)
        send(window, 0x10e, 0, 0)
    key(window, 0x25)
    expected = b"".join(pack(">BBxxI", 4, down, sym)
                        for sym in (0x01004e2d, 0x01006587, 0xff51) for down in (1, 0))
    assert read(rfb, len(expected)) == expected


def tcp_window(window, rfb, confirm, pixels):
    wait_for_desktop(window)
    assert menu_items(window, "quality", checked=True) == {1}
    assert {6, 7} <= menu_items(window, "quality")
    menu_items(window, "quality", select=6)
    assert read(rfb, 16) == pushing(1600, 900, 80000)
    assert display_request(rfb) == (1280, 720, 1280, 720)
    confirm(1280, 720, 1280, 720, 80000)
    rfb.sendall(pixels(1280, 720, 0xbb3344))
    cw, ch = size(window)
    wait_for(lambda: snapshot(window, None)(cw // 2, ch // 2)[2] > 160)
    assert menu_items(window, "quality", checked=True) == {1, 6}
    menu_items(window, "quality", select=7)
    assert read(rfb, 16) == pushing(1280, 720)
    assert display_request(rfb) == (1600, 900, 1600, 900)
    confirm(1600, 900, 1600, 900)
    rfb.sendall(pixels(1600, 900, 0x336699))
    wait_for(lambda: snapshot(window, None)(cw // 2, ch // 2)[2] < 90)
    assert menu_items(window, "quality", checked=True) == {1}
    assert menu_items(window, "resolution", checked=True) == {15}
    menu_items(window, "resolution", select=17)
    w, h, lw, lh = display_request(rfb)
    assert (w, h) == (lw * 2, lh * 2)
    confirm(w, h, lw, lh)
    rfb.sendall(pixels(w, h, 0x1111dd))
    cw, ch = size(window)
    wait_for(lambda: snapshot(window, None)(cw // 2, ch // 2)[0] > 175)
    assert menu_items(window, "resolution", checked=True) == {17}
    side_row(window, "resolution", invoke=False)
    snapshot(window, "tcp-virtual-retina")
    key(window, 0x1b)


def run(proc, server):
    window = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(window, 101))
    time.sleep(.15)
    home_click(window, "virtual_display")
    home_click(window, "customize")
    home_click(window, "performance")
    for i, text in enumerate(("127.0.0.2:" + str(server.getsockname()[1]), "fixture", "test")):
        fill(user.GetDlgItem(window, 101 + i), text)
    send(window, 0x111, 1, 0)
    with closing(server.accept()[0]) as peer:
        peer.settimeout(9)
        exercise(peer, "media_retina", lambda rfb, present: check(window, peer, rfb, present))
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 101)))
    home_click(window, "tcp_virtual")
    snapshot(window, "tcp-virtual-login")
    fill(user.GetDlgItem(window, 103), "test")
    send(window, 0x111, 1, 0)
    with closing(server.accept()[0]) as peer:
        peer.settimeout(9)
        virtual_display(peer, "tcp_virtual", (1600, 900),
                        lambda *args: tcp_window(window, *args))
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 101)))
    send(window, 0x10, 0, 0)
    assert proc.wait(timeout=4) == 0


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as profile, closing(socket.socket()) as server:
        server.bind(("127.0.0.2", 0))
        server.listen(1)
        server.settimeout(8)
        proc = launch_viewer(sys.argv[1], quiet_environment(profile), activate=True)
        try:
            run(proc, server)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
