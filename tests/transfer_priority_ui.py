"""Replay encrypted uploads through a 5 Mb/s FIFO and measure keys and clicks at the peer."""
from concurrent.futures import ThreadPoolExecutor
from contextlib import closing
import json
from pathlib import Path
import select
import socket
from statistics import median
from struct import pack, unpack
import sys
import tempfile
import time

from apple_desktop import setup
from apple_records import Records
from loopback import handshake, listener, read, rect, update
from tasks_ui import button, field
from ui_smoke import (fill, find_viewer, home_click, key, menu_items, mouse, paint_controls, quiet_environment, send,
                      size as window_size, transfer_dialog, user, wait_for, wait_for_desktop, wait_for_keyboard)
from ui_viewer import launch_viewer


class Uplink:
    """Model a 5 Mb/s FIFO, including headers. Idle time earns no credit."""
    rate = 625_000

    def __init__(self, sock):
        self.sock = sock
        self.next = 0
        self.queued = 0

    def recv(self, size):
        data = self.sock.recv(size)
        now = time.perf_counter()
        # A late wake-up can overlap transmission only for bytes that
        # were already queued before the previous deadline.
        known = min(self.queued, len(data))
        self.queued -= known
        self.next += known / self.rate
        if len(data) > known:
            self.next = max(self.next, now) + (len(data) - known) / self.rate
        # Accumulate sub-millisecond headers. Peek at most half a file
        # block, so a long stall cannot release a burst of blocks.
        if self.next - now >= .001:
            queued = 0
            if select.select([self.sock], [], [], 0)[0]:
                queued = len(self.sock.recv(16384, socket.MSG_PEEK))
            now = time.perf_counter()
            if self.next > now:
                self.queued = queued
                time.sleep(self.next - now)
        return data

    def sendall(self, data):
        self.sock.sendall(data)


def exercise(win, peer, payloads, mode):
    conn = Records(peer, b"fixture")
    assert handshake(peer, "mac", 16, 8, commands={18, 31, 33, 34}, channel=conn)
    assert setup(conn, "transfer")
    picture = update(rect(0, 0, 16, 8, 0, bytes(512)))
    conn.send_record(picture)
    wait_for_desktop(win)
    wait_for(lambda: user.GetWindowLongW(win, -20) & 0x10)
    menu_items(win, "transfer", select=65)
    review = transfer_dialog(win)
    conn.sock = Uplink(peer)
    button(review, 1)
    wait_for(lambda: not user.IsWindow(review))
    wait_for_keyboard(win)
    started = time.perf_counter()
    sent, received, up, times = [], [], [], []
    count = 0 if mode == "idle" else 10
    # Use ten distinct keys unaffected by Caps Lock, IME or the host keyboard layout.
    keys = [(0x70 + i, 0xffbe + i) for i in range(5)] + [(0x24 + i, 0xff50 + i) for i in range(5)]
    positions = []
    width, height = window_size(win)

    def send_input():
        for i in range(count):
            time.sleep(.125)
            sent.append(time.perf_counter())
            if mode == "clicks":
                mouse(win, width * (3 if i % 2 == 0 else 5) // 8, height // 2)
            else:
                key(win, keys[i][0])

    offset = index = probes = 0
    tx = None
    last_frame = started
    with ThreadPoolExecutor(max_workers=1) as worker:
        inputs = worker.submit(send_input)
        while index < len(payloads) or len(up) < count:
            first = read(conn, 1)[0]
            now = time.perf_counter()
            assert now - started < 22, (index, offset, len(received))
            if now - last_frame > .65:
                conn.send_record(picture)
                last_frame = now
            if first == 3:
                request = read(conn, 9)
                if request == pack(">B4H", 0, 0, 0, 1, 1):
                    probes += 1
                    conn.send_record(update(rect(0, 0, 1, 1, 0, bytes(4))))
                    last_frame = now
                continue
            if first == 5:
                mask, x, y = unpack(">BHH", read(conn, 5))
                arrival = time.perf_counter()
                assert mask in (0, 1) and x < 16 and y < 8, (mask, x, y)
                if mask == 1:
                    assert mode == "clicks" and len(received) == len(up) < len(sent)
                    assert (x < 8) == (len(received) % 2 == 0), (x, y, positions)
                    positions.append((x, y))
                    received.append(arrival)
                elif mode == "clicks" and len(up) < len(received):
                    assert positions[-1] == (x, y)
                    up.append(arrival)
                continue
            if first == 4:
                assert mode == "keys"
                down, symbol = unpack(">BxxI", read(conn, 7))
                entries = received if down else up
                assert len(entries) < count and symbol == keys[len(entries)][1], (symbol, down, len(entries))
                entries.append(time.perf_counter())
                continue
            assert first == 0x22, first
            zero, size, version, code, transfer = unpack(">BIHHI", read(conn, 13))
            assert not zero and version == 1
            data = read(conn, size - 8)
            if code == 2:
                assert tx is None and data.endswith(b"~/Downloads\0")
                tx = transfer
            assert tx == transfer
            name, expected = payloads[index]
            if code == 101:
                assert data.endswith(name.encode() + b"\0")
            elif code == 102:
                length = len(data) - 4
                assert 0 < length <= 32768 and data == field(expected[offset:offset + length])
                offset += length
                if not index:
                    times.append((time.perf_counter(), offset))
            elif code == 104:
                assert offset == len(expected)
                conn.send_record(b"\x22\0" + field(pack(">HHIH", 1, 200, tx, 0)))
                index += 1
                offset = 0
                tx = None
            else:
                assert code in (2, 100)
        inputs.result()
    assert len(received) == len(up) == count
    assert all(a <= b for a, b in zip(received, up))
    delays = [round((a - b) * 1000, 1) for a, b in zip(received, sent)]
    end, total = times[-1]
    assert end - started >= total / Uplink.rate, "File arrived faster than the simulated uplink"
    idle, prefix = next((t, n) for t, n in times if t > started + 2.5)
    speed = (total - prefix) * 8 / (end - idle) / 1e6
    result = dict(seconds=round(end - started, 3), bytes=total, probes=probes,
                  median_ms=median(delays) if delays else None, idle_mbps=round(speed, 3))
    if mode == "clicks":
        result.update(clicks_ms=delays, positions=positions, releases=len(up))
    else:
        result.update(keys_ms=delays)
    print(json.dumps(result), flush=True)
    return result


def run(exe, mode):
    assert Path(exe).name.lower() == "clipboard_fixture.exe"
    with tempfile.TemporaryDirectory() as folder, closing(listener()) as server:
        files = [("one file.bin", bytes(range(256)) * (3 * 4096)), ("文件.txt", "测试".encode())]
        for name, contents in files:
            (Path(folder) / name).write_bytes(contents)
        proc = launch_viewer(exe, quiet_environment(folder), activate=True)
        try:
            win = wait_for(lambda: find_viewer(proc.pid))
            wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 101)))
            paint_controls(win)
            fill(user.GetDlgItem(win, 101), "127.0.0.1:" + str(server.getsockname()[1]))
            fill(user.GetDlgItem(win, 102), "fixture")
            fill(user.GetDlgItem(win, 103), "test")
            assert user.SetPropW(win, "CorgiDeskTestFiles", 1)
            home_click(win, "clipboard")
            send(win, 0x111, 1, 0)
            with closing(server.accept()[0]) as peer:
                peer.settimeout(5)
                result = exercise(win, peer, files, mode)
            wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 101)))
            return result
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()


if __name__ == "__main__":
    if "--measure" in sys.argv:
        run(sys.argv[1], "idle" if "--idle" in sys.argv else "clicks" if "--clicks" in sys.argv else "keys")
    else:
        for mode in ("keys", "clicks"):
            result = run(sys.argv[1], mode)
            assert result["median_ms"] < 250 and max(result[mode + "_ms"]) < 1000, result
            assert result["idle_mbps"] > 3.5, result
