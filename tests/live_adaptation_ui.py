"""Observe the real viewer changing push requests on one encrypted connection."""
from contextlib import closing
from struct import pack
from tempfile import TemporaryDirectory
import select
import socket
import time

from apple_desktop import pushing, virtual_display
from history_ui import endpoint, viewer
from loopback import listener, read, rect, secure_desktop, update
from ui_smoke import fill, home_click, send, size, user, wait_for, wait_for_desktop


def exercise(virtual, slow_layout=False, manual=False, shared_drop=False):
    with closing(listener()) as server, TemporaryDirectory() as folder, viewer(folder) as win:
        if virtual:
            home_click(win, "virtual_display")
        if manual:
            home_click(win, "customize")
            home_click(win, "bandwidth")
        for i, text in enumerate((endpoint(server), "fixture", "test")):
            fill(user.GetDlgItem(win, 101 + i), text)
        send(win, 0x111, 1, 0)
        w, h = (1600, 900) if slow_layout else (1280, 720) if virtual else (320, 200)

        def verify(channel, *_):
            wait_for_desktop(win)
            changes = []

            def request():
                kind = read(channel, 1)
                assert kind == b"\x09", ("Expected a subscription", kind, changes)
                packet = kind + read(channel, 15)
                us = int.from_bytes(packet[4:8], "big")
                assert packet == pushing(w, h, us), packet
                changes.append(us)
                return us

            def recover(limit=48):
                for i in range(limit):
                    channel.send_record(update(rect(0, 0, 96, 64, 0, bytes([i]) * 24576)))
                    if select.select([sock], [], [], .045)[0] and request() == 0:
                        return
                raise AssertionError(("Did not release pacing", changes))

            if manual:
                # Sparse input should not wait for a paced virtual display.
                # A single real burst must reinstate the user's cap.
                width, height = size(win)
                point = (height // 2 << 16) | (width // 2)
                # An early pointer must go out immediately, but the first
                # push-rate change waits for evidence of a quiet desktop.
                send(win, 0x200, 0, point)
                assert read(channel, 6)[:2] == bytes([5, 0])
                assert request() == 0
                frame = update(rect(8, 8, 96, 64, 0, bytes(24576)))
                channel.send_record(frame)
                assert request() == 80000
                send(win, 0x200, 0, point + 1)
                assert read(channel, 6)[:2] == bytes([5, 0])
                assert request() == 0
                channel.send_record(frame)
                assert request() == 80000
                assert not channel.pending and not select.select([sock], [], [], .4)[0]
                send(win, 0x200, 0, point + 2)
                assert request() == 0
                assert read(channel, 6)[:2] == bytes([5, 0])
                assert request() == 80000, "The idle screen should reacquire the manual cap"

            if manual or shared_drop:
                sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                if shared_drop:
                    time.sleep(.30)
                # An isolated slow update should not trigger an early limit.
                large = update(rect(20, 20, 125, 100, 0, bytes(50000)))
                wire = channel.record(large)
                sock.sendall(wire[:4096])
                time.sleep(.08)
                sock.sendall(wire[4096:16384])
                assert not select.select([sock], [], [], .08)[0]
                sock.sendall(wire[16384:])

                def partial(first, end, expect_cap):
                    # Prepare the records outside the 200 ms busy window.
                    # Allow the last full update to drain before the split.
                    packets = [channel.record(large) for _ in range(4)]
                    wire = channel.record(large)
                    for packet in packets[:-1]:
                        sock.sendall(packet)
                        time.sleep(.055)
                    sock.sendall(packets[-1])
                    time.sleep(.025)
                    sock.sendall(wire[:first])
                    time.sleep(.08)
                    sock.sendall(wire[first:end])
                    if expect_cap:
                        assert select.select([sock], [], [], .4)[0], ("Missing protection", first, end)
                        assert request() == 250000
                    else:
                        assert not select.select([sock], [], [], .08)[0], ("Unexpected protection", first, end)
                    sock.sendall(wire[end:])
                    channel.send_record(large)
                    if expect_cap:
                        assert select.select([sock], [], [], .45)[0] and request() == (80000 if manual else 0)
                    assert not channel.pending and not select.select([sock], [], [], .25)[0]

                # A fast update restores the original interval. Only shared
                # pixels count progress after an initial buffered burst.
                partial(4096, 16384, True)
                partial(8192, 28672, shared_drop)
                if shared_drop:
                    partial(24576, 40960, False)  # Almost complete.
                    partial(4096, 32768, False)  # Over half arrived after timing began.
                return

            if virtual:
                recover(limit=90 if slow_layout else 48)
                assert changes == [40000, 0], changes
                if slow_layout:
                    return
            for i in range(4):
                frame = update(rect(20, 20, 125, 100, 0, bytes([i]) * 50000))
                channel.send_record(frame[:1000])
                time.sleep(.080)
                channel.send_record(frame[1000:])
            assert select.select([sock], [], [], 1)[0], ("Did not slow down", changes)
            congested = request()
            assert 80000 < congested <= 250000, changes
            # A quiet push connection can leave the next click waiting a
            # second. Resume short intervals only when the user acts.
            time.sleep(.90)
            # The four transfers can trigger two successive increases.
            # Verify the second one before sending the pointer and require
            # the latest protection to return when traffic resumes.
            if channel.pending or select.select([sock], [], [], 0)[0]:
                previous = congested
                congested = request()
                assert previous + 20000 <= congested <= 250000, changes
            width, height = size(win)
            point = (height // 2 << 16) | (width // 2)
            send(win, 0x200, 0, point)
            assert select.select([sock], [], [], 1)[0], "No pointer on the desktop"
            assert request() == (0 if virtual else 40000), changes
            assert read(channel, 6)[:2] == bytes([5, 0])
            send(win, 0x200, 0, point + 1)
            assert read(channel, 6)[:2] == bytes([5, 0]), "Repeated subscription on a small move"
            channel.send_record(update(rect(8, 8, 96, 64, 0, bytes(24576))))
            assert request() == congested, "Resuming heavy traffic lost the previous protection"
            recover(limit=110)
            # Short transfers occupy the whole link even when individual
            # rectangles take under 30 ms. Keep using push subscriptions.
            start = len(changes)
            for i in range(66):
                frame = update(rect(8, 8, 96, 64, 0, bytes([i]) * 24576))
                channel.send_record(frame[:1000])
                time.sleep(.024)
                channel.send_record(frame[1000:])
                while channel.pending or select.select([sock], [], [], 0)[0]:
                    request()
            assert any(us >= 80000 for us in changes[start:]), changes
            recover(limit=110)
            # Minimizing and restoring must resume the same connection.
            send(win, 5, 1, 0)  # WM_SIZE, SIZE_MINIMIZED
            assert request() == 0xffffffff
            send(win, 5, 0, height << 16 | width)
            assert read(channel, 10) == pack(">BB4H", 3, 1, 0, 0, w, h)
            assert request() == 0
            channel.send_record(update(rect(0, 0, 2, 1, 0, bytes(8))))
            assert not select.select([sock], [], [], .3)[0], "Unexpected subscription or partial refresh"
            print(f"{w}x{h} push intervals (us): {changes}")

        with closing(server.accept()[0]) as sock:
            sock.settimeout(5)
            if slow_layout:
                virtual_display(sock, "tcp_slow_start", (w, h), verify, interval=80000)
            elif virtual:
                time.sleep(.16)
                virtual_display(sock, "tcp_virtual", (w, h), verify, interval=80000)
            else:
                client = secure_desktop(sock, "mac", w, h, commands={9, 33}, username=b"fixture")
                client.sendall(update(rect(0, 0, w, h, 0, bytes(w * h * 4))))
                assert read(client, 16) == pushing(w, h)
                verify(client)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 103)))


if __name__ == "__main__":
    exercise(False, shared_drop=True)
    exercise(True, manual=True)
    exercise(True, slow_layout=True)
    exercise(False)
    exercise(True)
