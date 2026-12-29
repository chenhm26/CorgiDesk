"""Manual viewer benchmark. Use an isolated Windows desktop and a local test build.

The synthetic Mac respects push requests, coalesces changes and only echoes
key counts in a colored tile. The delay and FIFO model do not contact NPS.
Run with the viewer path and optional link rate in Mb/s. Add --slow-greeting
after the rate to replay a 78 ms service response. Use --shared for the
physical desktop, --manual-low for an explicit virtual cap or --vary to
switch from 50 Mb/s to the given rate at 4 s and back at 11 s. Add --scaling
to --shared to honor remote scaling and redraw the same logical region at
the requested pixel density. Use --4k for a 48-second scaled shared-screen
run with independently scheduled packets. Add --batched to deliver due
packets at the viewer polling cadence instead. For a fixed --4k rate, add
--burst-credit to allow up to 32 KiB of credit at 50 Mb/s between updates.
For --4k --vary, --burst-credit recovers only to 5 Mb/s with that credit.
Add --long-dip to recover at 16 s and observe a total of 62 seconds.
Use --paced to schedule packets independently for a virtual or shared
screen. Combine --vary with --one-frame to limit just one update, or
with --from-5 to drop from 5 Mb/s and return to 5 Mb/s. For a single
raw rectangle without burst credit, --trace-keys prints a per-key
breakdown after the capture. Each line contains key and update indices,
desktop width, tile width and height, encrypted bytes, Mb/s, push delay
and seven timing values plus total feedback. Times are in milliseconds.
The values are send time, input transit, time before submission, existing
backlog, transmission, return half-RTT and time to read the result.

Combine --slow-greeting with --tiles, --packed-tiles or --mixed-tiles.
Use --4k for a shared screen or --paced for a fixed virtual display.
These scenarios send small updates in separate records, grouped in
one record, or with a few larger updates. Use
--manual-low for an explicit cap. The workload increases from 4 to
18 s with a 2 MiB queue. Use --vary to start at the specified rate,
recover to 50 Mb/s after 12 s and keep up the load until 44 s.
Timing is observational.
"""
from collections import deque
from contextlib import closing
import math
import os
from queue import SimpleQueue
import select
import socket
from struct import pack, unpack
import sys
import tempfile
import threading
import time
import zlib

from apple_desktop import layout, virtual_display, pushing
from loopback import read, rect, secure_desktop, update
from ui_smoke import (fill, find_viewer, home_click, key, quiet_environment, send, size, snapshot,
                      user, wait_for, wait_for_desktop, wait_for_keyboard)
from ui_viewer import launch_viewer

if not __debug__ or os.environ.get("CORGIDESK_ISOLATED_UI") != "1":
    raise RuntimeError("Use an isolated desktop with Python assertions enabled")
count = 100
mbps = float(sys.argv[2]) if len(sys.argv) > 2 else 5.0
assert 1 <= mbps <= 1000
single_record = 65498
flags = set(sys.argv[3:])
trace_keys = "--trace-keys" in flags
flags.discard("--trace-keys")
assert flags <= {"--slow-greeting", "--vary", "--shared", "--manual-low", "--scaling",
                 "--4k", "--batched", "--burst-credit", "--long-dip", "--paced",
                 "--one-frame", "--from-5", "--tiles", "--packed-tiles", "--mixed-tiles"}
slow_greeting = "--slow-greeting" in flags
uhd = "--4k" in flags
assert uhd or "--batched" not in flags
shared = uhd or "--shared" in flags
scaling = uhd or "--scaling" in flags
assert not scaling or shared
manual = "--manual-low" in flags
vary = "--vary" in flags
credit = "--burst-credit" in flags
long_dip = "--long-dip" in flags
assert not long_dip or (uhd and vary)
assert not credit or (uhd and "--batched" not in flags and mbps <= 50)
assert not (credit and vary) or mbps < 5
paced = "--paced" in flags
one_frame = "--one-frame" in flags
from_five = "--from-5" in flags
assert not (paced or one_frame or from_five) or not uhd
assert not one_frame or (vary and mbps < 50)
assert not from_five or (vary and mbps < 5)
resume_at = 16 if long_dip else 11
initial_rate = 5 if from_five else 50
recovery_rate = 5 if credit else initial_rate
tile_flags = flags & {"--tiles", "--packed-tiles", "--mixed-tiles"}
tiled = bool(tile_flags)
assert not trace_keys or not (tiled or credit)
if tiled:
    assert len(tile_flags) == 1 and (uhd or not shared) and slow_greeting
    assert not (long_dip or credit or one_frame or from_five or "--batched" in flags)
    if vary:
        assert mbps < 50
        initial_rate, resume_at = mbps, 12
assert not (shared and manual) or tiled
queue_kib = 2048 if tiled else 256
queue_bytes = queue_kib * 1024
low = not shared and (manual or slow_greeting)
width, height = (1280, 720) if low else (1600, 900)
if scaling:
    width, height = (3840, 2160) if uhd else (1920, 1080)
tile = (250, 200) if uhd else (125, 100)
initial_us = 80000 if low else 0
rtt = .080
tick = .050
period = .480 if uhd else .200
if tiled:
    tick, period = .080, .480 if vary else .240
    motion_end = 44 if vary else 18
elif long_dip:
    period = .620
clock = time.perf_counter


class Relay:
    """FIFO serializes the actual encrypted bytes and delays one direction by half an RTT."""

    def __init__(self, sock):
        self.sock = sock
        self.rate = initial_rate if vary else mbps
        self.bytes_sent = 0
        self.scheduled = deque()
        self.tail = self.maximum = 0.
        self.eligible = 0.
        self.burst = credit and not vary

    def sendall(self, wire):
        now = clock()
        self.bytes_sent += len(wire)
        self.tail = max(self.tail, now)
        rate = self.rate * 125000
        if self.burst:
            # A token bucket can refill while waiting for the next small tile.
            self.eligible = max(self.eligible, now - 32768 / rate)
        for i in range(0, len(wire), 2048):
            data = wire[i:i + 2048]
            if self.burst:
                self.eligible += len(data) / rate
                self.tail = max(self.tail, self.eligible) + len(data) / (50 * 125000)
            else:
                self.tail += len(data) / rate
            self.schedule((self.tail + rtt / 2, data))

    def schedule(self, entry):
        self.scheduled.append(entry)

    def flush(self, now):
        while self.scheduled and self.scheduled[0][0] <= now:
            self.sock.sendall(self.scheduled.popleft()[1])

    def recv(self, n):
        return self.sock.recv(n)

    def close(self):
        pass


class PacedRelay(Relay):
    """Keep screen sampling and input generation out of the packet clock."""

    def __init__(self, sock):
        super().__init__(sock)
        self.scheduled = SimpleQueue()
        self.error = None
        self.late = []
        self.sender = threading.Thread(target=self.deliver, daemon=True)
        self.sender.start()

    def schedule(self, entry):
        self.scheduled.put(entry)

    def deliver(self):
        try:
            while (entry := self.scheduled.get()) is not None:
                due, data = entry
                remaining = due - clock()
                if remaining > .0004:
                    time.sleep(remaining - .0003)
                while clock() < due:
                    time.sleep(0)
                self.late.append(clock() - due)
                self.sock.sendall(data)
        except Exception as exc:
            self.error = exc

    def flush(self, now):
        if self.error:
            raise self.error

    def close(self):
        self.scheduled.put(None)
        self.sender.join(timeout=5)
        assert not self.sender.is_alive()
        self.flush(0)
        if self.late:
            print("Packet scheduling lag P95 (us):", p95(self.late, 1_000_000))


def p95(values, units=1000):
    return round(units * sorted(values)[math.ceil(.95 * len(values)) - 1])


def measure(window, client, first_factor=None):
    wait_for_desktop(window)
    wait_for_keyboard(window)
    time.sleep(.25)
    factory = PacedRelay if paced or (uhd and "--batched" not in flags) else Relay
    with closing(factory(client.sock)) as relay:
        capture(window, client, relay, first_factor)


def update_cost(w, h):
    size = 4 * w * h + 16
    records = math.ceil(size / 32768) if size > single_record else 1
    return size + records * 39


def tile_sizes(dimensions, motion):
    # Calibrate at a scaled width of 1280. The mixed group is close in
    # total bytes to the uniform group but has only a few larger updates.
    shape = (32, 24) if motion else (20, 17)
    sizes = [shape] * 20
    if "--mixed-tiles" in flags and motion:
        sizes = [(18, 16)] * 16 + [(28, 32)] * 4 + [(100, 70)]
    factor = dimensions[0] / 1280
    return [(round(tw * factor), round(th * factor)) for tw, th in sizes]


def send_tiles(client, dimensions, sizes, color):
    # The counter is centered. Other tiles occupy an upper strip.
    w, h = dimensions
    parts = []
    for i, (tw, th) in enumerate(sizes):
        x, y = ((w - tw) // 2, (h - th) // 2) if not i else ((i - 1) % 10 * tw, (i - 1) // 10 * th)
        parts.append(update(rect(x, y, tw, th, 0, color * (tw * th))))
    if "--packed-tiles" in flags:
        parts = [b"".join(parts)]
    for part in parts:
        if len(part) > single_record:
            client.sendall(part)
        else:
            client.send_record(part)
    return len(sizes)


def capture(window, client, relay, first_factor):
    w, h = size(window)
    sock = client.sock
    sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    client.sock = relay
    sent, received, seen = [], [], []
    traces = []
    changes, upstream = [], deque()
    dimensions = width, height
    announced = {dimensions}
    tile_w, tile_h = tile
    scales = []
    waiting = False
    start = clock()
    if first_factor is not None:
        upstream.append((start, "scale", first_factor))
    next_key, end = start, start + count * period
    observed = frames = last_sent = released = limited_frames = 0
    interval = initial_us / 1_000_000
    last_frame = last_check = 0
    # Poll just this viewer. If multiple key counts are coalesced, charge
    # them all up to the first visible tile that covers them.
    while len(seen) < count:
        now = clock()
        assert now < start + count * period * (1 + max(1, 8 / mbps)) + 4, (frames, observed, len(received), len(seen))
        if len(sent) < count and now >= next_key:
            sent.append(now)
            key(window, 0x25)
            next_key += period
        while client.pending or select.select([sock], [], [], 0)[0]:
            kind = read(client, 1)[0]
            at = clock() + rtt / 2
            if kind == 4:
                down, symbol = unpack(">BxxI", read(client, 7))
                assert symbol == 0xff51
                if down:
                    assert len(received) == released
                    received.append(at)
                    upstream.append((at, "key", len(received)))
                else:
                    released += 1
                    assert released == len(received)
            elif kind == 9:
                data = bytes([kind]) + read(client, 15)
                delay = unpack(">I", data[4:8])[0]
                assert any(data == pushing(*extent, delay) for extent in announced), data
                upstream.append((at, "delay", delay))
            elif scaling and kind == 8:
                factor, = unpack(">xd", read(client, 9))
                assert 0 < factor <= 1
                upstream.append((at, "scale", factor))
            elif scaling and kind == 3:
                assert unpack(">B4H", read(client, 9)) == (0, 0, 0, *dimensions)
                upstream.append((at, "redraw", None))
            else:
                raise AssertionError(kind)
        while upstream and upstream[0][0] <= now:
            at, name, value = upstream.popleft()
            if name == "key":
                observed = value
            elif name == "scale":
                dimensions = round(width * value), round(height * value)
                tile_w, tile_h = (round(edge * value) for edge in tile)
                announced.add(dimensions)
                scales.append((round(at - start, 2), dimensions))
                client.send_record(layout(*dimensions, value))
                waiting = True
            elif name == "redraw":
                pixels = zlib.compress(bytes(4 * math.prod(dimensions)))
                client.send_record(update(rect(0, 0, *dimensions, 6, pack(">I", len(pixels)) + pixels)))
                waiting = False
            else:
                interval = value / 1_000_000
                changes.append((round(at - start, 2), int(value / 1000)))
        if vary:
            elapsed = now - start
            if elapsed >= resume_at or (one_frame and limited_frames):
                relay.rate = recovery_rate
                relay.burst = credit
            elif not tiled and elapsed >= 4:
                relay.rate = mbps
        # Coalesce source changes while the receiver requests a slower cadence.
        # Account for the header and framing of each update. The separate
        # record budget is conservative when several tiles share a record.
        if tiled:
            sizes = tile_sizes(dimensions, 4 <= now - start < motion_end)
            cost = sum(update_cost(tw, th) for tw, th in sizes)
        else:
            cost = update_cost(tile_w, tile_h)
        fits = max(0., relay.tail - now) * relay.rate * 125000 + cost <= queue_bytes
        if not waiting and (now < end or observed > last_sent) and fits and now >= last_frame + max(tick, interval):
            if trace_keys:
                before = relay.bytes_sent
                queued = clock()
                available = max(queued, relay.tail)
            last_sent = observed
            last_frame = now
            color = pack("<BBBB", 40 + observed * 2, frames % 200, 218, 0)
            # Count the backlog before an image, excluding its own fragments.
            relay.maximum = max(relay.maximum, relay.tail - clock())
            if tiled:
                frames += send_tiles(client, dimensions, sizes, color)
            else:
                x = (dimensions[0] - tile_w) // 2
                y = (dimensions[1] - tile_h) // 2
                image = update(rect(x, y, tile_w, tile_h, 0, color * (tile_w * tile_h)))
                if len(image) > single_record:
                    client.sendall(image)
                else:
                    client.send_record(image)
                frames += 1
                if trace_keys:
                    # One update can acknowledge several keys. Charge each
                    # up to the first update carrying its count or higher.
                    while len(traces) < observed:
                        traces.append((frames, dimensions[0], tile_w, tile_h, relay.bytes_sent - before,
                                       f"{relay.rate:g}", round(interval * 1000), queued, available, relay.tail))
            if vary and relay.rate == mbps:
                limited_frames += 1
        relay.flush(now)
        if now - last_check >= .016:
            last_check = now
            if scaling:
                w, h = size(window)
            # Small tiles may not reach the center of the whole client.
            center_y = h // 2
            if tiled:
                dpi = user.GetDpiForWindow(window) / 96
                bar = round((54 if w >= round(940 * dpi) else 98) * dpi)
                center_y = (h + bar) // 2
            b, g, r = snapshot(window, None)(w // 2, center_y)
            if r >= 210:
                n = round((b - 40) / 2)
                assert 0 <= n <= len(received), (n, b, g, r)
                while len(seen) < n:
                    seen.append(clock())
        time.sleep(.001)
    assert len(sent) == len(received) == released == len(seen) == count
    lag = [b - a for a, b in zip(sent, seen)]
    upstream_ms = [b - a for a, b in zip(sent, received)]
    if trace_keys:
        assert len(traces) == count
        for i, trace in enumerate(traces):
            queued, available, tail = trace[-3:]
            milestones = [sent[i], received[i], queued, available, tail, tail + rtt / 2, seen[i]]
            assert milestones == sorted(milestones), (i, milestones)
            spans = [round((b - a) * 1000, 3) for a, b in zip(milestones, milestones[1:])]
            assert abs(sum(spans) - lag[i] * 1000) < .01
            print("trace", i + 1, *trace[:-3], round((sent[i] - start) * 1000, 3),
                  *spans, round(lag[i] * 1000, 3))
    if scaling or tiled:
        print("Scale changes (s, pixels):", scales, "encrypted image stream bytes:", relay.bytes_sent)
    if vary or tiled:
        windows = [(0, 4), (5, 11), (14, 20)]
        if tiled and vary:
            windows = [(0, 4), (4, 12), (12, 20), (20, 32), (32, 44), (44, 48)]
        elif tiled:
            windows = [(0, 4), (4, 8), (8, 14), (14, 18), (18, 21), (21, 24)]
        elif long_dip:
            windows = [(0, 4), (5, 16), (18, 26), (27, 43), (44, 62)]
        elif uhd:
            windows.append((21, 48))
        print("Feedback P95 (ms):", {f"{a}-{b}s": p95([delay for t, delay in zip(sent, lag) if a <= t - start < b])
                                     for a, b in windows})
    if one_frame:
        assert limited_frames == 1
    print(f"Feedback max={round(max(lag) * 1000)}ms over_1s={sum(v > 1 for v in lag)}")
    rate = f"{mbps:g}"
    if vary:
        rate = f"{rate} -> {recovery_rate}"
        if not tiled:
            rate = f"{initial_rate} -> {rate}"
    print(f"{width}x{height}, initial push {initial_us // 1000}ms, {rate} Mb/s 80ms RTT {queue_kib}KiB queue, {len(sent)} keys, {len(received)} delivered, {len(seen)} observed, frames={frames}, "
          f"input_p95={p95(upstream_ms)}ms feedback_p95={p95(lag)}ms last_key={round(lag[-1] * 1000)}ms "
          f"maximum_fifo={round(1000 * relay.maximum)}ms changes(seconds,ms)={changes}", flush=True)


# Do not count local 4K compression time as a slow first delivery.
black = zlib.compress(bytes(width * height * 4)) if uhd else None
with tempfile.TemporaryDirectory() as folder, closing(socket.socket()) as server:
    server.bind(("127.0.0.2", 0))
    server.listen(1)
    server.settimeout(10)
    proc = launch_viewer(sys.argv[1], quiet_environment(folder), activate=True)
    try:
        win = wait_for(lambda: find_viewer(proc.pid))
        wait_for(lambda: user.GetDlgItem(win, 101))
        time.sleep(.2)
        if not shared:
            home_click(win, "virtual_display")
        if manual:
            home_click(win, "customize")
            home_click(win, "bandwidth")
        for i, text in enumerate(("127.0.0.2:" + str(server.getsockname()[1]), "fixture", "test")):
            fill(user.GetDlgItem(win, 101 + i), text)
        send(win, 0x111, 1, 0)
        with closing(server.accept()[0]) as peer:
            peer.settimeout(10)
            if slow_greeting:
                time.sleep(.078)
            if shared:
                commands = {8, 9, 33} if scaling else {9, 33}
                client = secure_desktop(peer, "mac", width, height, commands=commands, username=b"fixture")
                if scaling:
                    client.send_record(layout(width, height, 1))
                pixels = black or zlib.compress(bytes(width * height * 4))
                client.sendall(update(rect(0, 0, width, height, 6, pack(">I", len(pixels)) + pixels)))
                first = read(client, 1)
                first_factor = None
                if uhd and first[0] == 8:
                    first_factor, = unpack(">xd", read(client, 9))
                    assert math.isclose(first_factor, 1280 / width)
                    first = read(client, 1)
                if tiled:
                    assert first_factor is not None, "Expected a scaled desktop after the slow greeting"
                request = first + read(client, 15)
                if uhd:
                    initial_us = unpack(">I", request[4:8])[0]
                    assert initial_us in (0, 80000)
                assert request == pushing(width, height, initial_us)
                measure(win, client, first_factor)
            else:
                virtual_display(peer, "tcp_virtual", (width, height), lambda client, *_: measure(win, client),
                                interval=initial_us)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 101)))
        send(win, 0x10, 0, 0)
        assert proc.wait(timeout=5) == 0
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()
