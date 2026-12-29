"""One shared-screen connection. Exercise actual scale requests and manual overrides."""
from contextlib import closing
from struct import pack, unpack
from tempfile import TemporaryDirectory
import select
import socket
import time
import zlib

from access_ui import accessible
from apple_desktop import counted, layout, pushing
from devices_ui import button, click
from history_ui import accept_login, endpoint, viewer
from loopback import listener, read, rect, secure_desktop, update
from ui_smoke import (fill, home_click, key, menu_items, owned_dialog, screen_point, send, side_row,
                      size, snapshot, user, wait_for, wait_for_desktop, wait_for_keyboard)


def exercise(mode):
    with closing(listener()) as server, TemporaryDirectory() as folder:
        if mode == "saved":
            with viewer(folder) as win:
                fill(user.GetDlgItem(win, 101), endpoint(server))
                click(win, 350, 434)
                panel = owned_dialog(win, 801)
                fill(user.GetDlgItem(panel, 801), "Saved Mac")
                button(panel, 1)
        with viewer(folder) as win:
            connect(win, server, mode)


def connect(win, server, mode):
    # Precompress a real BGRA pixel. Inflating a single repeated zero byte
    # can take the entire fast-start window on a busy test machine.
    initial_image = None
    if mode in ("coalesced4k", "flight4k", "fixed4k"):
        blue = bytes.fromhex("ce643000")
        initial_image = zlib.compress(blue * (3840 * 2160))
    startup = mode in ("first_slow", "idle_slow", "manual_slow", "nearby")
    if mode in ("manual", "manual4k", "partial", "wheel4k", "fixed4k", "manual_slow"):
        home_click(win, "customize")
        home_click(win, "balanced")
    for i, text in enumerate((endpoint(server), "fixture", "test")):
        fill(user.GetDlgItem(win, 101 + i), text)
    # Be ready to send the banner while the viewer finishes its UI work.
    assert user.PostMessageW(win, 0x111, 1, 0)
    with closing(accept_login(server) if mode == "saved" else server.accept()[0]) as sock:
        if initial_image is not None:
            sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        if mode in ("unconfirmed", "quiet_start"):
            time.sleep(.16)
        large = mode.endswith("4k")
        if mode in ("slow4k", "manual4k") or (startup and mode != "nearby"):
            time.sleep(.078)
        width, height = (3840, 2160) if large else (1920, 1080)
        initial_size = (1920, 1080) if mode == "retina4k" else (width, height)
        commands = {8, 9, 23, 33} if mode == "resize_input" else {8, 9, 33}
        peer = secure_desktop(sock, "mac", *initial_size, commands=commands, username=b"fixture")

        def requests():
            scales, pictures, pushes = [], [], []
            while peer.pending or select.select([sock], [], [], .12)[0]:
                kind = read(peer, 1)[0]
                if kind == 8:
                    scales.append(unpack(">xd", read(peer, 9))[0])
                elif kind == 3:
                    request = unpack(">B4H", read(peer, 9))
                    assert request[:3] == (0, 0, 0), request
                    pictures.append(request[-2:])
                elif kind == 9:
                    pushes.append(unpack(">xHI4H", read(peer, 15))[1])
                else:
                    raise AssertionError(kind)
            print(mode, "scale", scales, "picture", pictures, "interval", pushes)
            return scales, pictures, pushes

        def picture(w, h, shade=0):
            pixels = zlib.compress(bytes([shade]) * (w * h * 4))
            peer.sendall(update(rect(0, 0, w, h, 6, counted(pixels))))

        def confirm(w, h):
            peer.sendall(layout(w, h, w / 1920))
            picture(w, h)
            scales, pictures, _ = requests()
            assert not scales and pictures == [(w, h)], (scales, pictures)

        def busy():
            for i in range(5):
                frame = update(rect(0, 0, 125, 100, 0, bytes([i]) * 50000))
                peer.send_record(frame[:1000])
                time.sleep(.080)
                peer.send_record(frame[1000:])
            scales, _, pushes = requests()
            assert any(0 < interval <= 250000 for interval in pushes), pushes
            return scales

        peer.sendall(layout(width, height, 1))
        if mode == "quiet_start":
            # A slow greeting and a layout without pixels select the
            # reduced startup subscription. Keep the same session open.
            sock.settimeout(4)
            assert read(peer, 10) == pack(">Bxd", 8, 2 / 3)
            assert read(peer, 16) == pushing(width, height, 80000)
            w, h = 1280, 720
            peer.send_record(layout(w, h, 2 / 3))
            assert read(peer, 10) == pack(">BB4H", 3, 0, 0, 0, w, h)
            assert read(peer, 16) == pushing(w, h, 80000)
            picture(w, h)
            wait_for_desktop(win)
            wait_for_keyboard(win)
            time.sleep(.85)

            def type_after_idle():
                key(win, 0x25)
                assert read(peer, 16) == pushing(w, h, 0), "Quiet input kept the startup interval"
                assert read(peer, 16) == pack(">BBxxIBBxxI", 4, 1, 0xff51, 4, 0, 0xff51)

            type_after_idle()
            # Keep typing while light replies arrive more often than
            # the initial 200 ms quiet check. Only stopping input should
            # restore the original interval.
            for _ in range(17):
                peer.send_record(update(rect(0, 0, 20, 20, 0, bytes(1600))))
                time.sleep(.1)
                key(win, 0x25)
                assert read(peer, 16) == pack(">BBxxIBBxxI", 4, 1, 0xff51, 4, 0, 0xff51), \
                    "The viewer restored its startup interval while typing"
            peer.send_record(update(rect(0, 0, 12, 12, 0, bytes(576))))
            assert not peer.pending and not select.select([sock], [], [], .15)[0]
            assert read(peer, 16) == pushing(w, h, 80000)
            type_after_idle()
            peer.send_record(update(rect(0, 0, 100, 100, 0, bytes(40000))))
            assert peer.pending or select.select([sock], [], [], 1)[0]
            assert read(peer, 16) == pushing(w, h, 80000)
            assert 6 in menu_items(win, "quality", checked=True)
            return
        if startup:
            # A quick first picture can be followed by a slow large change.
            # Only the automatic, newly opened, high-latency case gets a
            # temporary cap. A single delay must not change the resolution.
            picture(width, height)
            assert requests() == ([], [], [0])
            wait_for_desktop(win)
            if mode == "idle_slow":
                time.sleep(.9)
            large = update(rect(0, 0, 125, 100, 0, bytes(50000)))
            part = peer.record(large)
            sock.sendall(part[:4096])
            time.sleep(.08)
            sock.sendall(part[4096:16384])
            expected = [250000] if mode == "first_slow" else []
            assert requests() == ([], [], expected), ("Unexpected startup pacing", mode)
            sock.sendall(part[16384:])
            peer.send_record(large)
            assert requests() == ([], [], [0] if expected else []), "Did not restore the original rate"
            return
        if initial_image is not None:
            peer.sendall(update(rect(0, 0, width, height, 6, counted(initial_image))))
            assert requests() == ([], [], [0])
            wait_for_desktop(win)
            cw, ch = size(win)
            assert snapshot(win, None)(cw // 2, ch // 2) == blue[:3]
            frame = update(rect(0, 0, 250, 200, 0, bytes(200000)))

            # A single slow update is not enough to lower shared resolution.
            peer.send_record(frame[:32768])
            time.sleep(.22)
            peer.sendall(frame[32768:])
            assert not requests()[0]

            if mode == "coalesced4k":
                # The last piece of a tiny update arrives in the same
                # record as a different, complete update.
                small = update(rect(0, 0, 20, 20, 0, bytes(1600)))
                peer.send_record(small[:1024])
                time.sleep(.060)
                part = peer.record(small[1024:] + update(rect(0, 0, 155, 100, 0, bytes(62000))))
                sock.sendall(part[:4096])
                time.sleep(.060)
                sock.sendall(part[4096:])
                assert not requests()[0], "Unrelated updates should not cause a scale change"
                return

            # The next update is still arriving. No redraw or coordinate
            # change is allowed before the peer confirms the new layout.
            peer.send_record(frame[:32768])
            time.sleep(.060)
            part = peer.record(frame[32768:65536])
            sock.sendall(part[:4096])
            time.sleep(.060)
            sock.sendall(part[4096:])
            scales, pictures, _ = requests()
            assert not pictures
            expected = [1280 / width] if mode == "flight4k" else []
            assert scales == expected, ("Scale during second slow update", scales)
            peer.sendall(frame[65536:])
            if expected:
                peer.send_record(layout(1280, 720, 1280 / width))
                picture(1280, 720)
            scales, pictures, _ = requests()
            assert not scales and pictures == ([(1280, 720)] if expected else []), (scales, pictures)
            return
        if mode in ("resize_input", "wheel4k"):
            # The server has acknowledged a new scale but the old picture
            # is still on screen. Input must keep pointing at its center.
            picture(width, height)
            wait_for_desktop(win)
            assert requests() == ([], [], [0])
            sock.settimeout(3)
            for choice, w, h in ((6, 1280, 720), (7, width, height)):
                menu_items(win, "quality", select=choice)
                assert requests()[0] == [w / width]
                peer.send_record(layout(w, h, w / width))
                assert requests()[1] == [(w, h)]
                wait_for_keyboard(win)
                cw, ch = size(win)
                dpi = user.GetDpiForWindow(win) / 96
                x, y = cw // 2, (ch + int((54 if cw >= 940 * dpi else 98) * dpi + .5)) // 2
                for message, mask in ((0x200, 0), (0x201, 1), (0x202, 0)):
                    send(win, message, mask, y << 16 | x)
                    kind, buttons, px, py = unpack(">BBHH", read(peer, 6))
                    assert (kind, buttons) == (5, mask)
                    assert abs(px - width // 2) <= 4 and abs(py - height // 2) <= 4, (choice, mask, px, py)
                send(win, 0x20a, 120 << 16, screen_point(win, x, y))
                if mode == "resize_input":
                    assert read(peer, 4) == b"\x17\x00\x00\x36"
                    assert unpack(">HH", read(peer, 54)[-4:]) == (px, py)
                else:
                    for mask in (8, 0):
                        assert unpack(">BBHH", read(peer, 6)) == (5, mask, px, py)
                # The next transition must start with the other size actually on screen.
                shade = 192 if choice == 6 else 64
                picture(w, h, shade)
                wait_for(lambda: snapshot(win, None)(cw // 2, ch // 2)[0] == shade)
            return
        if mode == "partial":
            # An unfinished second tile must not postpone the original
            # fallback indefinitely, nor trigger a stream of full requests.
            start = time.monotonic()
            peer.send_record(update(rect(0, 0, 16, 16, 0, bytes(1024))))
            patch = update(rect(0, 16, 125, 100, 0, bytes(50000)))
            for offset in range(0, 12000, 1000):
                peer.send_record(patch[offset:offset + 1000])
                time.sleep(.075)
            wait_for_desktop(win)
            assert time.monotonic() - start < 2.25, "First picture fallback was extended"
            assert requests() == ([], [(width, height)], [0])
            return
        if mode == "relay1080":
            # Metadata can arrive immediately. The first actual image is
            # still crossing a relay. Don't queue another full-size copy.
            pixels = zlib.compress(bytes(width * height * 4))
            frame = update(rect(0, 0, width, height, 6, counted(pixels)))
            for offset in range(0, 6000, 1000):
                peer.send_record(frame[offset:offset + 1000])
                time.sleep(.095)
            scales, refreshes, intervals = requests()
            assert scales == [2 / 3] and intervals == [80000], (scales, intervals)
            assert not refreshes, refreshes
            peer.send_record(frame[6000:])
            confirm(1280, 720)
            wait_for_desktop(win)
            assert 6 not in menu_items(win, "quality", checked=True)
            return
        if mode == "automatic":
            # The fast case must not wait for a request before delivering pixels.
            picture(width, height)
            wait_for_desktop(win)
        if mode in ("relay4k", "retina4k"):
            # A nearby relay can answer immediately but deliver the first
            # picture slowly. No full-speed push should be armed yet.
            time.sleep(.18)
        initial, refreshes, intervals = requests()
        if mode == "automatic":
            assert not refreshes and intervals == [0], (refreshes, intervals)
        if large:
            # A relay can queue many full-sized pictures before the first
            # congestion sample. Check the very first subscription.
            if mode != "manual4k":
                assert initial == [1 / 3] and intervals and min(intervals) > 0
                peer.sendall(layout(1280, 720, 1 / 3))
                picture(1280, 720)
                assert requests()[1] == [(1280, 720)]
            else:
                assert not initial
                picture(width, height)
            wait_for_desktop(win)
            assert 6 not in menu_items(win, "quality", checked=True)
            return
        assert initial == ([2 / 3] if mode == "unconfirmed" else []), initial
        if mode != "automatic":
            picture(1920, 1080)
            wait_for_desktop(win)
        if mode == "unconfirmed":
            # The Mac keeps sending the original size after a low-bandwidth request.
            assert 6 in menu_items(win, "quality", checked=True)
            small = update(rect(0, 0, 32, 32, 0, bytes(4096)))
            for _ in range(3):
                time.sleep(.53)
                peer.send_record(small)
            assert requests()[0] == [2 / 3]
            time.sleep(1.35)
            peer.send_record(small)
            assert not requests()[0], "No endless retries"
            confirm(1280, 720)
        elif mode in ("manual", "saved"):
            for control, zh, en in (("quality", "均衡", "Balanced"), ("resolution", "原始", "Native")):
                side_row(win, control, invoke=False)
                label = accessible(win)[0]
                if control == "resolution":
                    snapshot(win, "shared-" + mode)
                key(win, 0x1b)
                assert zh in label or en in label, label
            assert not busy(), "Manual Balanced must keep native resolution"
        else:
            assert 6 not in menu_items(win, "quality", checked=True)
            assert busy() == [2 / 3], "Busy automatic session stayed at native size"
            confirm(1280, 720)
            # Cancelling the temporary reduction must take priority over further congestion.
            menu_items(win, "quality", select=7)
            assert requests()[0] == [1.0]
            confirm(1920, 1080)
            assert not busy(), "User explicitly restored native resolution"
            menu_items(win, "quality", select=6)
            assert requests()[0] == [2 / 3]
            confirm(1280, 720)
            assert 6 in menu_items(win, "quality", checked=True)
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 103)))


if __name__ == "__main__":
    for scenario in ("first_slow", "idle_slow", "manual_slow", "nearby",
                     "resize_input", "partial", "relay1080",
                     "saved", "manual", "automatic", "unconfirmed", "quiet_start"):
        exercise(scenario)
