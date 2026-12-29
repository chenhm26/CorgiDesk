"""Exercise demand-driven Apple DCT updates on one encrypted connection."""
from contextlib import closing
from struct import pack, unpack
from tempfile import TemporaryDirectory
import select
import socket
import time
import zlib

from apple_desktop import adaptive, counted, encodings, layout, pushing, repeat, virtual_display
from history_ui import endpoint, viewer
from loopback import listener, read, rect, secure_desktop, update
from ui_smoke import (fill, home_click, menu_items, send, size, snapshot, user, wait_for,
                      wait_for_desktop, wait_for_keyboard)


def pending_reduction():
    """A delayed scale reply must not postpone DCT throttling."""
    with closing(listener()) as server, TemporaryDirectory() as folder, viewer(folder) as win:
        for i, text in enumerate((endpoint(server), "fixture", "test")):
            fill(user.GetDlgItem(win, 101 + i), text)
        send(win, 0x111, 1, 0)
        w, h = 1920, 1080
        with closing(server.accept()[0]) as sock:
            sock.settimeout(4)
            peer = secure_desktop(sock, "mac", w, h, commands={8, 9, 33}, username=b"fixture")

            def picture(width, height, shade):
                data = zlib.compress(bytes([shade]) * (width * height * 4))
                peer.sendall(update(rect(0, 0, width, height, 6, counted(data))))

            def click_center(boost=None):
                wait_for_keyboard(win)
                cw, ch = size(win)
                dpi = user.GetDpiForWindow(win) / 96
                bar = int((54 if cw >= 940 * dpi else 98) * dpi + .5)
                point = ((ch + bar) // 2 << 16) | (cw // 2)
                for message, mask in ((0x201, 1), (0x202, 0)):
                    send(win, message, mask, point)
                    packet = read(peer, 6)
                    # After 750 ms of quiet the first button down can also
                    # lift a slow subscription. Check that exact update, then
                    # still require both pointer messages in order.
                    if packet[0] == 9:
                        packet += read(peer, 10)
                        assert mask == 1 and packet == boost, packet
                        packet = read(peer, 6)
                    kind, buttons, x, y = unpack(">BBHH", packet)
                    assert (kind, buttons) == (5, mask), (packet, mask)
                    assert abs(x - w // 2) <= 4 and abs(y - h // 2) <= 4, (x, y)

            peer.send_record(layout(w, h, 1))
            picture(w, h, 0)
            assert read(peer, 16) == pushing(w, h)
            wait_for_desktop(win)
            menu_items(win, "quality", select=6)
            assert read(peer, 10) == pack(">Bxd", 8, 2 / 3)
            assert read(peer, 16) == pushing(w, h)
            tables = b"\x02" + bytes([1]) * 128
            peer.send_record(update(rect(0, 0, 0, 0, 1011, counted(tables))))
            data = adaptive(repeat(3, 4000), ("00000000" + "10101010" * 8) * 4000)
            frame = update(rect(0, 0, 640, 400, 1011, counted(data)))

            def slow_frame(delay):
                peer.send_record(frame[:1000])
                time.sleep(delay)
                peer.send_record(frame[1000:])

            def wait_for_demand(width, height):
                while peer.pending or select.select([sock], [], [], .4)[0]:
                    packet = read(peer, 16)
                    if packet == pushing(width, height, 0xffffffff):
                        break
                    rate = int.from_bytes(packet[4:8], "big")
                    assert packet == pushing(width, height, rate), packet
                else:
                    raise AssertionError("Did not stop slow DCT pushes")
                assert read(peer, 10) == pack(">BB4H", 3, 1, 0, 0, width, height)

            def confirm(width, height, shade):
                peer.send_record(layout(width, height, width / w))
                assert read(peer, 10) == pack(">BB4H", 3, 0, 0, 0, width, height)
                packet = read(peer, 16)
                rate = int.from_bytes(packet[4:8], "big")
                assert rate <= 250000 and packet == pushing(width, height, rate), packet
                boost = pushing(width, height, 40000) if rate > 80000 else None
                click_center(boost)
                picture(width, height, shade)
                cw, ch = size(win)
                wait_for(lambda: snapshot(win, None)(cw // 2, ch // 2)[0] == shade)
                click_center(boost)

            for _ in range(2):
                slow_frame(.08)
            wait_for_demand(w, h)
            click_center()
            confirm(1280, 720, 160)

            # Pulling changes alone may not be enough. Two slow replies
            # should still be able to reduce the shared picture by one step.
            time.sleep(.55)
            peer.send_record(update(rect(0, 0, 0, 0, 1011, counted(tables))))
            for _ in range(2):
                slow_frame(.08)
            wait_for_demand(1280, 720)
            slow_frame(.22)
            assert read(peer, 10) == pack(">BB4H", 3, 1, 0, 0, 1280, 720)
            slow_frame(.22)
            assert read(peer, 10) == pack(">Bxd", 8, .5), "Slow replies froze automatic scaling"
            assert read(peer, 16) == pushing(1280, 720, 0xffffffff)
            confirm(960, 540, 96)


def slow_dct(virtual, automatic=False, partial=None, after_pause=None):
    """Check push, demand and recovery on one Mac session."""
    assert partial in (None, "buffered", "measured")
    assert after_pause is None or partial
    assert not automatic or virtual
    manual = virtual and not (automatic or partial)
    with closing(listener()) as server, TemporaryDirectory() as folder, viewer(folder) as win:
        if virtual:
            home_click(win, "virtual_display")
        if manual or (virtual and partial):
            home_click(win, "customize")
            # A delayed greeting may select a smaller screen in Auto. Keep
            # the geometry fixed for split records. Auto has its own case.
            home_click(win, "bandwidth" if manual else "balanced")
        for i, text in enumerate((endpoint(server), "fixture", "test")):
            fill(user.GetDlgItem(win, 101 + i), text)
        send(win, 0x111, 1, 0)
        shared = (800, 600) if after_pause else (640, 480)
        w, h = (1280, 720) if manual else (1600, 900) if virtual else shared
        incremental = pack(">BB4H", 3, 1, 0, 0, w, h)

        def verify(channel, *_):
            wait_for_desktop(win)
            tables = b"\x02" + bytes([1]) * 128
            channel.send_record(update(rect(0, 0, 0, 0, 1011, counted(tables))))
            frames = []
            for pattern in ("10101010", "01010101"):
                tile = "00000000" + pattern * 8
                data = adaptive(repeat(3, 2000), tile * 2000)
                frames.append(update(rect(0, 0, 400, 320, 1011, counted(data))))

            def pending(delay):
                return channel.pending or select.select([sock], [], [], delay)[0]

            def subscription():
                packet = read(channel, 16)
                interval = int.from_bytes(packet[4:8], "big")
                assert packet == pushing(w, h, interval), packet
                return interval

            if partial:
                # Check measured small changes, or a relay that buffered
                # the first 8 KiB of a slow region before our first read.
                tile = "00000000" + "10101010" * 8
                if partial == "measured":
                    data = adaptive(repeat(3, 512), tile * 512)
                    small = update(rect(0, 0, 256, 128, 1011, counted(data)))
                    for _ in range(6):
                        wire = channel.record(small)
                        sock.sendall(wire[:2048])
                        time.sleep(.015)
                        sock.sendall(wire[2048:])
                        time.sleep(.017)
                    assert not pending(.001), "Small changes alone paused the desktop"
                    first, end, delay = 2048, 6144, .023
                else:
                    first, end, delay = 8192, 20480, .048 if virtual else .08

                data = adaptive(repeat(3, 4000), tile * 4000)
                image = update(rect(0, 0, 640, 400, 1011, counted(data)))

                def send_part():
                    wire = channel.record(image)
                    sock.sendall(wire[:first])
                    time.sleep(delay)
                    sock.sendall(wire[first:end])
                    return wire[end:]

                if partial == "buffered":
                    tail = send_part()
                    assert not pending(.055), "A single buffered region paused the desktop"
                    sock.sendall(tail)
                    # Let the viewer decode the completed region before timing
                    # the next one. Back-to-back sends can put the next 8 KiB
                    # in the decoder's queue and shorten a 48 ms read to 35 ms.
                    assert not pending(.030), "A single complete region paused the desktop"
                tail = send_part()
                assert pending(.45), ("Missed slow DCT region", partial, virtual)
                assert subscription() == 0xffffffff
                assert not pending(.08)
                sock.sendall(tail)
                assert read(channel, 10) == incremental
                assert not pending(.18)
                if after_pause:
                    after_pause(channel, sock, incremental, tile, w, h)
                return

            def overload():
                # Keep sending, even after a slower subscription. Split each
                # image across records so its transfer time is observable.
                start = time.perf_counter()
                for i in range(90):
                    frame = frames[i % 2]
                    channel.send_record(frame[:1000])
                    time.sleep(.027)
                    channel.send_record(frame[1000:])
                    # Leave room for a reply but keep the link busy. A 3 ms
                    # sleep plus scheduling overhead can leave less than 85%
                    # of each window occupied. A timed select can cost a tick.
                    time.sleep(.001)
                    if pending(0) and subscription() == 0xffffffff:
                        break
                else:
                    mean_ms = (time.perf_counter() - start) * 1000 / 90
                    raise AssertionError(f"DCT push did not pause after 90 frames ({mean_ms:.2f} ms/frame, {virtual=})")
                assert read(channel, 10) == incremental

            if virtual:
                # At one rectangle per interval even modest traffic can
                # delay the other parts of a virtual display for a second.
                tile = "00000000" + "10101010" * 8
                data = adaptive(repeat(3, 400), tile * 400)
                block = update(rect(0, 0, 160, 160, 1011, counted(data)))
                for _ in range(10):
                    channel.send_record(block)
                    if pending(.092) and subscription() == 0xffffffff:
                        break
                else:
                    raise AssertionError("Paced virtual rectangles kept blocking the next region")
                assert read(channel, 10) == incremental
            else:
                overload()
            if automatic:
                # A slow handshake no longer reflects available capacity.
                # An unchanged initial cap would make us reenter on-demand
                # mode before the periodic speed-up sees enough samples.
                data = adaptive(repeat(3, 6000), tile * 6000)
                large = update(rect(0, 0, 800, 480, 1011, counted(data)))
                for _ in range(90):
                    channel.send_record(large)
                    kind = read(channel, 1)
                    if kind == b"\x09":
                        packet = kind + read(channel, 15)
                        assert packet == pushing(w, h, 40000), ("Initial cap after recovery", packet)
                        return
                    assert kind + read(channel, 9) == incremental
                raise AssertionError("Sustained fast updates never resumed push delivery")

            assert not pending(.15), "Queued another request before a reply"
            # Input must still go out while waiting for an image.
            width, height = size(win)
            send(win, 0x200, 0, (height // 2 << 16) | (width // 2))
            assert read(channel, 6)[:2] == bytes([5, 0])
            assert not pending(.08), "No burst before the first answer"
            if not virtual:
                # While a picture is in progress it is unsafe to treat
                # a delayed response as a static desktop and restart push.
                channel.send_record(frames[0][:1000])
                assert not pending(1.55), "Resumed push in the middle of a slow picture"
                channel.send_record(frames[0][1000:])
                assert read(channel, 10) == incremental
                # Allow the slow-transfer guard to expire before testing
                # the next input. Do not duplicate the pending request.
                assert not pending(.30)

            for frame in frames:
                channel.send_record(frame)
                assert read(channel, 10) == incremental
                assert not pending(.08)
            # Both types of desktop can rotate through regions.
            # Send the pointer before allowing a brief burst.
            point = (height // 2 << 16) | (width // 2)
            send(win, 0x200, 0, point + 1)
            assert read(channel, 6)[:2] == bytes([5, 0])
            assert pending(.55), "No prompt feedback for the new pointer"
            assert subscription() == (0 if virtual else 5000)
            assert subscription() == 0xffffffff
            assert read(channel, 10) == incremental
            assert not pending(.14)
            # A static desktop may never answer an incremental request.
            assert pending(3), "Did not resume continuous updates after quiet"
            resumed = subscription()
            assert (80000 if virtual else 0) <= resumed <= 250000
            assert not pending(.18)

            # Minimizing while a request is outstanding must cancel
            # its timeout, otherwise it could resume a hidden session.
            overload()
            send(win, 5, 1, 0)
            assert subscription() == 0xffffffff
            assert not pending(1.45)
            send(win, 5, 0, height << 16 | width)
            assert read(channel, 10) == incremental
            assert (80000 if virtual else 0) <= subscription() <= 250000
            channel.send_record(frames[0])
            assert not pending(.12)

            if not virtual:
                # Check the middle of a second slow record, before the
                # remaining encrypted bytes are available. The first
                # record alone must not cause a pause.
                time.sleep(.55)
                tile = "00000000" + "10101010" * 8
                data = adaptive(repeat(3, 4000), tile * 4000)
                large = update(rect(0, 0, 640, 400, 1011, counted(data)))

                def first_part():
                    wire = channel.record(large)
                    sock.sendall(wire[:4096])
                    time.sleep(.08)
                    sock.sendall(wire[4096:16384])
                    return wire[16384:]

                tail = first_part()
                assert not pending(.055), "Unexpected pause on a single slow record"
                sock.sendall(tail)
                tail = first_part()
                assert pending(.45), "No pause during the second slow record"
                assert subscription() == 0xffffffff
                assert not pending(1.6), "Resumed push before finishing the triggering record"
                sock.sendall(tail)
                assert read(channel, 10) == incremental
                assert not pending(.22)
                assert pending(2) and subscription() <= 250000

                # After enough traffic even on a paused subscription,
                # reserve the next push for a click. Never delay its input.
                overload()
                for _ in range(12):
                    channel.send_record(frames[0])
                    assert read(channel, 10) == incremental
                time.sleep(.08)
                send(win, 0x200, 0, point + 2)
                assert read(channel, 6)[:2] == bytes([5, 0])
                assert not pending(.04), "Heavy hover queued more pictures"
                send(win, 0x201, 1, point + 2)
                assert read(channel, 6)[:2] == bytes([5, 1])
                assert subscription() == 5000
                assert subscription() == 0xffffffff
                assert read(channel, 10) == incremental
                send(win, 0x202, 0, point + 2)
                assert read(channel, 6)[:2] == bytes([5, 0])
                assert pending(2) and subscription() <= 250000

            if virtual:
                # A manual change must take effect on this connection.
                # The outstanding request must not override it later.
                overload()
                menu_items(win, "quality", select=2)
                encodings(channel, "full")
                assert read(channel, 10) == pack(">BB4H", 3, 0, 0, 0, w, h)
                assert 80000 <= subscription() <= 250000
                channel.send_record(update(rect(0, 0, 2, 1, 0, bytes(8))))
                assert not pending(1.45)
                assert 2 in menu_items(win, "quality", checked=True)

        with closing(server.accept()[0]) as sock:
            sock.settimeout(5)
            if partial == "buffered" or partial is None:
                sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            if virtual:
                mode = "tcp_slow_start" if automatic else "tcp_virtual"
                virtual_display(sock, mode, (w, h), verify, interval=0 if partial else 80000)
            else:
                channel = secure_desktop(sock, "mac", w, h, commands={9, 33}, username=b"fixture")
                channel.sendall(update(rect(0, 0, w, h, 0, bytes(w * h * 4))))
                assert read(channel, 16) == pushing(w, h)
                verify(channel)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 103)))


if __name__ == "__main__":
    slow_dct(False, partial="measured")
    slow_dct(False, partial="buffered")
    slow_dct(True, partial="buffered")
    pending_reduction()
    slow_dct(False)
    slow_dct(True)
    slow_dct(True, automatic=True)
