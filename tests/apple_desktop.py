"""Apple Standard quality loopback. Synthetic accounts and screen data only."""
from contextlib import closing
from pathlib import Path
from struct import pack, unpack
from tempfile import TemporaryDirectory
import subprocess
import sys
import time
import zlib

from loopback import handshake, listener, read, rect, update
from apple_records import Records, aes


def counted(body):
    return pack(">I", len(body)) + body


def repeat(command, count):
    count -= 17
    assert 128 <= count < 16384
    return f"{command:03b}11111{128 | (count & 127):08b}{count >> 7:08b}"


def adaptive(commands, data=""):
    def packed(bits):
        bits += "01101101"
        bits = bits.ljust((len(bits) + 7) // 8 * 8, "0")
        return int(bits, 2).to_bytes(len(bits) // 8, "big")
    command = packed("0" + commands)
    return bytes([0, 6, 15, 0, 0, 6 + len(command)]) + command + packed(data)


def setup(conn, mode):
    assert read(conn, 20) == pack(">Bxxx4B3H3B3x", 0, 32, 24, 0, 1, 255, 255, 255, 16, 8, 0)
    encodings(conn, mode)
    w, h = (1920, 1080) if mode in ("controls", "slow") else (16, 8)
    assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, w, h)
    return True


def encodings(conn, mode):
    msg, count = unpack(">BxH", read(conn, 4))
    assert msg == 2
    enc = unpack(">" + "i" * count, read(conn, count * 4))
    assert {0, 6, -223, -224, 1104, 1105} <= set(enc)
    assert 1010 not in enc and 16 not in enc
    assert (1011 in enc) == (mode != "full")
    if mode != "full":
        assert enc.index(1011) < enc.index(6)


def layout(w, h, factor):
    data = pack(">5HIIHdd40x", 5, 1920, 1080, w, h, 1, 4, 1, 1.0, factor)
    return update(rect(0, 0, 0, 0, 1105, pack(">H", len(data)) + data))


def display_layout(screen, w, h, factor=1, pixels=(1920, 1080), monitors=2, mirror_factor=None):
    # Adjacent displays and a mirror of the main one.
    width, height = pixels
    screens = [(14, 1, 0), (42, 0, width), (97, 0, 2 * width)][:monitors]
    screens.append((43, 2, 0))
    data = pack(">5HIIH", 5, w, h, w, h, screen, 4, len(screens))
    for number, flags, left in screens:
        bounds = (0, left, height, left + width)
        scale = mirror_factor if flags == 2 and mirror_factor is not None else factor
        data += pack(">ddI8HI16x", 1, scale, number, *bounds, *bounds, flags)
    return rect(0, 0, 0, 0, 1105, pack(">H", len(data)) + data)


def pushing(w, h, interval=0):
    return pack(">BBHI4H", 9, 0, 1, interval, 0, 0, w, h)


def desktop(sock, mode, commands):
    channel = Records(sock)
    w, h = (1920, 1080) if mode in ("controls", "slow") else (16, 8)
    assert handshake(sock, "mac", w, h, commands=commands | {18}, clipboard=False, channel=channel)
    assert setup(channel, mode)
    return channel


def control(conn):
    # Input still uses the original coordinates until the Mac confirms scaling.
    conn = desktop(conn, "controls", {8, 9, 10, 23, 33})
    conn.sendall(layout(1920, 1080, 1))
    assert read(conn, 10) == pack(">Bxd", 8, 2 / 3)
    assert read(conn, 16) == pushing(1920, 1080)
    conn.sendall(layout(1280, 720, 2 / 3))
    assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, 1280, 720)
    assert read(conn, 16) == pushing(1280, 720)
    keyboard = b"com.apple.keylayout.UnicodeHexInput"
    conn.sendall(update(rect(0, 0, 0, 0, 1109, pack(">H", len(keyboard)) + keyboard),
                        rect(0, 0, 0, 0, 1011, counted(b"\x02" + bytes([1]) * 128)),
                        rect(0, 0, 8, 8, 1011, counted(adaptive("0000"))),
                        rect(8, 0, 8, 8, 1011, counted(adaptive("0000"))))[:-6])
    # Hold the final bytes back until the viewer has sent input.
    assert read(conn, 12) == b"".join(pack(">BBHH", 5, btn, 960, 540) for btn in (2, 0))
    for dx, dy in ((0, 40), (-10, 0)):
        event = read(conn, 58)
        assert event[:8] == bytes.fromhex("170000360001000b")
        assert unpack(">iii", event[26:38]) == (dx, dy, 0)
        assert unpack(">IHH", event[50:]) == (2, 960, 540)
    assert read(conn, 16) == b"".join(pack(">BBxxI", 4, down, 0xffe7) for down in (1, 0))
    # When the Mac explicitly reports Unicode Hex Input, keep Option down
    # across both UTF-16 units. Never send a surrogate as a standalone keysym.
    assert read(conn, 8) == pack(">BBxxI", 4, 1, 0xffe7)
    for digit in b"d83dde42":
        assert read(conn, 16) == b"".join(pack(">BBxxI", 4, down, digit) for down in (1, 0))
    assert read(conn, 8) == pack(">BBxxI", 4, 0, 0xffe7)
    assert read(conn, 4) == bytes.fromhex("0a000000")
    assert read(conn, 4) == bytes.fromhex("0a000001")
    assert read(conn, 16) == pushing(1280, 720, 0xffffffff)
    assert read(conn, 10) == pack(">BB4H", 3, 1, 0, 0, 1280, 720)
    assert read(conn, 16) == pushing(1280, 720)
    conn.sendall(adaptive("0000")[-6:])
    while conn.recv(4096):
        pass


def check_link(sock, mode):
    if mode in ("recover", "recover_copy"):
        conn = Records(sock)
        assert handshake(sock, "mac", 16, 8, commands={9, 18, 31, 33, 34}, channel=conn)
        assert setup(conn, mode)
    else:
        conn = desktop(sock, mode, {9, 33})
    sock.settimeout(9)
    image = rect(0, 0, 16, 8, 0, bytes(512))
    conn.send_record(update(image))
    assert read(conn, 16) == pushing(16, 8)
    if mode == "idle":
        assert read(conn, 16) == pushing(16, 8, 0xffffffff)
    else:
        assert read(conn, 14) == pack(">BBxxIBBHH", 4, 1, 97, 5, 1, 4, 3)
    if mode == "recover_copy":
        from apple_peer import reply, request
        conn.send_record(reply(request(conn), "before interruption"))
    if mode == "recover":
        # Hold the only upload receipt until after the interruption.
        transaction = None
        for command in (2, 100, 101, 102, 104):
            kind, length, version, code, tx = unpack(">HIHHI", read(conn, 14))
            assert (kind, version, code) == (0x2200, 1, command)
            if transaction is None:
                transaction = tx
            assert tx == transaction
            body = read(conn, length - 8)
            if command == 102:
                assert body == counted(b"sent once")

    # A static desktop does not send incremental updates. Only the tiny,
    # non-incremental picture request should be sent, even when minimized.
    assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, 1, 1)
    probe = time.monotonic()
    corner = update(rect(0, 0, 1, 1, 0, bytes(4)))
    if mode == "link_timeout":
        sock.settimeout(18)
        assert not conn.recv(1)
        assert 14.7 < time.monotonic() - probe < 17
        return
    if mode == "idle":
        conn.send_record(corner)
        assert read(conn, 10) == pack(">BB4H", 3, 1, 0, 0, 16, 8)
        assert read(conn, 16) == pushing(16, 8)
    else:
        time.sleep(5)
        # A receipt and a whole old image in one record predate the refresh request.
        receipt = b"\x22\0" + counted(pack(">HHIH", 1, 200, transaction, 0)) if mode == "recover" else b""
        conn.send_record(receipt + corner + update(image))
        assert read(conn, 14) == pack(">BBxxIBBHH", 4, 0, 97, 5, 0, 4, 3)
        assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, 16, 8)
        conn.send_record(corner * 2)
        time.sleep(0.3)
        conn.send_record(update(rect(8, 0, 8, 8, 0, b"\x12" * 256)))
        time.sleep(0.2)
        conn.send_record(update(rect(0, 0, 8, 8, 0, b"\x34" * 256)))
        if mode == "recover_copy":
            conn.send_record(reply(request(conn), "after recovery"))
    assert read(conn, 16) == b"".join(pack(">BBxxI", 4, down, 98) for down in (1, 0))


def virtual_display(sock, mode, preset=(1280, 720), ready=None, interval=0):
    from apple_media import compact_layout, display_layout as single, display_request

    channel = Records(sock)
    commands = {8, 9, 13, 18, 33}  # no media command
    if mode != "tcp_refused":
        commands.add(29)
    assert handshake(sock, "mac", 16, 8, commands=commands, clipboard=False, channel=channel)
    if mode == "tcp_refused":
        assert not channel.recv(1)
        return
    # UI tests use the host monitor. The protocol fixture sets a known refresh rate.
    hz = None if ready else (120 if mode == "tcp_virtual" else 60)
    actual = display_request(channel, dynamic=False, expected_hz=hz)
    assert actual == preset * 2, ("Initial virtual display", actual, preset * 2)
    setup(channel, mode)
    if mode == "tcp_multi":
        channel.sendall(update(display_layout(0xffffffff, 16, 8)))
        assert not channel.recv(1)
        return
    if mode == "tcp_timeout":
        sock.settimeout(9)
        assert not channel.recv(1)
        return

    def pixels(w, h, color, y=0):
        data = zlib.compress(pack("<I", color) * (w * h))
        return update(rect(0, y, w, h, 6, counted(data)))

    # The old physical screen must never be shown. Send the first layout
    # and a stale full picture before the dynamic mode has been confirmed.
    channel.sendall(single(*preset, *preset) + pixels(*preset, 0x123456))
    assert display_request(channel, expected_hz=hz) == preset * 2

    def confirm(w, h, lw, lh, delay=interval):
        channel.sendall(compact_layout(w, h, lw, lh, True))
        assert read(channel, 10) == pack(">BB4H", 3, 0, 0, 0, w, h)
        assert read(channel, 16) == pushing(w, h, delay)

    if mode == "tcp_slow_start":
        time.sleep(.55)
    confirm(*preset, *preset)
    if mode == "tcp_partial":
        channel.sendall(pixels(preset[0], 8, 0xff))
        assert read(channel, 10) == pack(">BB4H", 3, 0, 0, 0, *preset)
        sock.settimeout(9)
        assert not channel.recv(1)
        return
    if mode == "tcp_pacing":
        # The prestaged full update is still arriving after 250 ms. A second
        # full request would enqueue another screen ahead of the next click.
        screen = pixels(*preset, 0x336699)
        for i in range(0, len(screen), 900):
            channel.send_record(screen[i:i + 900])
            time.sleep(.075)
    else:
        channel.sendall(pixels(*preset, 0x336699))
    if ready:
        ready(channel, confirm, pixels)
        return
    assert display_request(channel, expected_hz=hz) == (800, 600, 400, 300)
    channel.sendall(pixels(16, 8, 0x123456))
    if mode == "tcp_resize_timeout":
        sock.settimeout(9)
        assert not channel.recv(1)
        return
    confirm(800, 600, 400, 300)
    channel.sendall(pixels(800, 300, 0xff00))
    time.sleep(.06)
    channel.sendall(pixels(800, 300, 0xff, 300))
    assert read(channel, 12) == b"".join(pack(">BBHH", 5, b, 799, 599) for b in (1, 0))


def exercise(conn, mode, folder):
    if mode == "tcp_pacing":
        def busy(channel, confirm, pixels):
            # Fragment four large rectangles. Their transfer time, not the
            # initial full frame or time spent idle, must slow future pushes.
            sock = channel.sock
            sock.settimeout(3)
            for i in range(4):
                data = update(rect(20, 20, 125, 100, 0, bytes([i]) * 50000))
                channel.send_record(data[:1000])
                time.sleep(.080)
                channel.send_record(data[1000:])
            push = read(channel, 16)
            delay = unpack(">I", push[4:8])[0]
            assert 80000 <= delay <= 250000 and push == pushing(1600, 900, delay), push
            # Each pair of slow updates can tighten the limit. Check the
            # second subscription, if any, and require that one on resume.
            head = read(channel, 1)
            if head == b"\x09":
                push = head + read(channel, 15)
                latest = unpack(">I", push[4:8])[0]
                assert latest % 10000 == 0, latest
                assert delay + 20000 <= latest <= 250000 and push == pushing(1600, 900, latest), push
                head = read(channel, 1)
            click = head + read(channel, 11)
            assert click == b"".join(pack(">BBHH", 5, b, 499, 450) for b in (1, 0)), click
            assert read(channel, 16) == pushing(1600, 900, 0xffffffff)
            assert read(channel, 10) == pack(">BB4H", 3, 1, 0, 0, 1600, 900)
            assert read(channel, 16) == push
            channel.sendall(pixels(4, 4, 0x4488))
            time.sleep(.08)

        return virtual_display(conn, mode, (1600, 900), busy)
    if mode.startswith("tcp_"):
        return virtual_display(conn, mode, interval=80000)
    if mode in ("idle", "recover", "recover_copy", "link_timeout"):
        return check_link(conn, mode)
    if mode in ("display_remove", "display_invalid", "display_unconfirmed"):
        conn = desktop(conn, mode, {9, 13, 33})
        third = display_layout(97, 16, 8, pixels=(16, 8), monitors=3)
        tables = rect(0, 0, 0, 0, 1011, counted(b"\x02" + bytes([1]) * 128))
        conn.sendall(update(third, tables, rect(0, 0, 16, 8, 0, pack("<I", 0x0000ff) * 128)))
        assert read(conn, 16) == pushing(16, 8)
        assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, 16, 8)

        # The Mac advertises both surviving monitors but only streams the main
        # one, even for a full update, until the display selection changes.
        both = display_layout(0xffffffff, 32, 8, pixels=(16, 8))
        left = rect(0, 0, 16, 8, 0, pack("<I", 0xff0000) * 128)
        right = rect(16, 0, 16, 8, 0, pack("<I", 0x00ff00) * 128)
        # A tile for the combined desktop may precede the new layout.
        x = 32 if mode == "display_invalid" else 24
        early = update(rect(x, 0, 8, 8, 1011, counted(adaptive("0000"))))
        following = update(left) if mode == "display_unconfirmed" else update(both, left)
        if mode != "display_remove":
            conn.send_record(early + following)  # The viewer may close at the first invalid header.
            assert not conn.recv(1)
            return
        # Split both the tile and the following layout across records.
        conn.sendall(early[:-2])
        conn.sendall(early[-2:] + following[:20])
        conn.sendall(following[20:])
        assert read(conn, 8) == pack(">BxxxI", 13, 42), "missing display reselection after unplug"
        assert read(conn, 8) == pack(">BBxxI", 13, 1, 0)
        assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, 32, 8)
        assert read(conn, 16) == pushing(32, 8)
        # A repeated layout must not trigger a second selection.
        conn.sendall(update(both, left, right))
        assert read(conn, 16) == pushing(32, 8)

        # Unplugging the last secondary leaves just the primary and its mirror.
        # Neither a mirror nor the removed display is a valid selection.
        assert read(conn, 8) == pack(">BxxxI", 13, 42)
        conn.sendall(update(display_layout(42, 16, 8, pixels=(16, 8)),
                            rect(0, 0, 16, 8, 0, pack("<I", 0x00ff00) * 128)))
        assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, 16, 8)
        assert read(conn, 16) == pushing(16, 8)
        conn.sendall(update(display_layout(0xffffffff, 16, 8, pixels=(16, 8), monitors=1), left))
        assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, 16, 8)
        assert read(conn, 16) == pushing(16, 8)
        assert read(conn, 16) == b"".join(pack(">BBxxI", 4, down, 97) for down in (1, 0))
        return
    if mode == "display_menu":
        peer = desktop(conn, mode, {9, 13, 33})

        def show_menu_screen(screen):
            peer.sendall(update(display_layout(screen, 16, 8, pixels=(16, 8)),
                                rect(0, 0, 16, 8, 0, pack("<I", screen) * 128)))

        show_menu_screen(14)
        assert read(peer, 16) == pushing(16, 8)
        chord = [(1, 0xffe4), (1, 0xffbf), (0, 0xffbf), (0, 0xffe4)]
        assert read(peer, 32) == b"".join(pack(">BBxxI", 4, down, key) for down, key in chord)
        show_menu_screen(42)  # Unsolicited change before the Down key is due.
        assert read(peer, 10) == pack(">BB4H", 3, 0, 0, 0, 16, 8)
        assert read(peer, 16) == pushing(16, 8)
        expected = b"".join(pack(">BBxxI", 4, down, ord("a")) for down in (1, 0))
        assert read(peer, 16) == expected, "a delayed menu key reached the next display"
        return
    if mode in ("display_pending", "display_paste"):
        peer = Records(conn)
        commands = {9, 13, 16, 18, 23, 31, 32, 33, 34}
        assert handshake(conn, "mac", 16, 8, commands=commands, channel=peer)
        assert setup(peer, mode)
        full = pack(">BB4H", 3, 0, 0, 0, 16, 8)

        def show(screen):
            picture = rect(0, 0, 16, 8, 0, pack("<I", screen) * 128)
            peer.send_record(update(display_layout(screen, 16, 8, pixels=(16, 8)), picture))

        show(14)
        assert read(peer, 16) == pushing(16, 8)
        if mode == "display_paste":
            def readback(content):
                header = read(peer, 16)
                assert header[:8] == pack(">II", 0x1f000000, 0)
                data = read(peer, unpack(">I", header[12:])[0])
                assert zlib.decompressobj().decompress(data).endswith(content)
                request = read(peer, 8)
                assert request[:4] == pack(">I", 0x0b000000)
                return header[:4] + request[4:] + header[8:] + data

            peer.send_record(readback(b"first"))
            show(42)
            assert read(peer, 26) == full + pushing(16, 8)
            image = readback(b"second")
            show(14)
            assert read(peer, 26) == full + pushing(16, 8)
            peer.send_record(image)
            peer.send_record(readback(b"third"))
            assert not peer.recv(1)
            return
        assert read(peer, 8) == pack(">BxxxI", 13, 42)
        assert read(peer, 10) == full, "input reached the Mac before display confirmation"
        show(14)  # A buffered update from the old screen is not confirmation.
        assert read(peer, 16) == pushing(16, 8)
        assert read(peer, 10) == full, "the old layout re-enabled input"
        show(42)
        assert read(peer, 10) == full
        assert read(peer, 16) == pushing(16, 8)
        assert read(peer, 10) == full, "an action on the unpainted display reached the Mac"
        peer.send_record(update(rect(0, 0, 16, 8, 0, pack("<I", 42) * 128)))
        assert read(peer, 6) == pack(">BBHH", 5, 0, 4, 2), "a move replayed a blocked drag on the next display"

        def check_button(mask, x, y):
            click = read(peer, 18)
            assert click[:2] == bytes([16, 0])
            assert aes(peer.key, click[2:], decrypt=True)[11:] == pack(">BHH", mask, x, y)

        for button in (8, 0, 2, 0, 0):
            check_button(button, 4, 2)
        check_button(1, 5, 3)
        assert read(peer, 6) == pack(">BBHH", 5, 1, 6, 4), "fresh drag was lost"
        check_button(0, 7, 5)
        assert read(peer, 16) == b"".join(pack(">BBxxI", 4, down, ord("b")) for down in (1, 0))
        assert read(peer, 8) == pack(">BxxxI", 13, 14)
        assert read(peer, 10) == full, "a rejected switch did not request a fresh picture"
        peer.send_record(update(rect(0, 0, 16, 8, 0, bytes(512))))
        assert read(peer, 16) == b"".join(pack(">BBxxI", 4, down, ord("a")) for down in (1, 0))
        return
    if mode in ("display_switch", "display_resume"):
        conn = desktop(conn, mode, {9, 13, 33})

        def picture(w, h, color):
            return rect(0, 0, w, h, 0, pack("<I", color) * (w * h))

        def monitors(screen, w, h):
            return display_layout(screen, w, h, pixels=(16, 8))

        conn.sendall(update(monitors(14, 16, 8), picture(16, 8, 0x112233)))
        assert read(conn, 16) == pushing(16, 8)
        if mode == "display_switch":
            # Release the old screen's modifier before selecting another one.
            assert read(conn, 16) == b"".join(pack(">BBxxI", 4, down, 0xffe1) for down in (1, 0))
            for index, (screen, width) in enumerate(((42, 16), (14, 16), (0, 32), (42, 16))):
                selected = pack(">BBxxI", 13, 1, 0) if not screen else pack(">BxxxI", 13, screen)
                assert read(conn, 8) == selected
                descriptor = monitors(screen or 0xffffffff, width, 8)
                if index == 0:
                    # A different monitor can have exactly the same dimensions.
                    conn.sendall(update(descriptor, picture(8, 8, 0x445500)))
                else:
                    conn.sendall(update(descriptor))
                # A confirmed screen change needs a whole image even at the same size.
                assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, width, 8), "screen switch did not request a full picture"
                assert read(conn, 16) == pushing(width, 8)
                if index == 0:
                    conn.sendall(update(rect(8, 0, 8, 8, 0, pack("<I", 0x445500) * 64)))
                else:
                    conn.sendall(update(picture(width, 8, 0x445500 + index)))
            # Repeated metadata must not cause another full-picture request.
            conn.sendall(update(monitors(42, 16, 8), picture(1, 1, 0x445503)))
            assert read(conn, 16) == pushing(16, 8)
        else:
            width = 16
            for index, next_width in enumerate((16, 8, 8)):
                assert read(conn, 16) == pushing(width, 8, 0xffffffff)
                rectangles = []
                if index == 0:
                    rectangles.append(monitors(42, 16, 8))
                elif index == 1:
                    rectangles.append(rect(0, 0, 8, 8, -223))
                rectangles.append(picture(1, 1, 0x778800 + index))
                conn.sendall(update(*rectangles))
                width = next_width
                if index < 2:
                    # Keep updates paused until the viewer becomes visible again.
                    assert read(conn, 16) == pushing(width, 8, 0xffffffff)
                if index == 0:
                    # A keepalive only refreshes one pixel, not the changed monitor.
                    assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, 1, 1)
                    conn.sendall(update(picture(1, 1, 0x778800)))
                incremental = int(index == 2)
                assert read(conn, 10) == pack(">BB4H", 3, incremental, 0, 0, width, 8), "resume did not refresh the changed desktop"
                assert read(conn, 16) == pushing(width, 8)
                conn.sendall(update(picture(width, 8, 0x778800 + index)))
        assert read(conn, 16) == b"".join(pack(">BBxxI", 4, down, 97) for down in (1, 0))
        return
    if mode.startswith("startup"):
        conn = desktop(conn, mode, {9, 33})
        conn.sendall(layout(16, 8, 1))
        assert read(conn, 16) == pushing(16, 8)
        stripe = bytes.fromhex("12345600") * 64
        corner = rect(12, 0, 4, 2, 0, b"\xff" * 32)
        if mode != "startup_complete":
            # A changing notification in the top right is not a complete screen,
            # even when its overlapping rectangles add up to the screen area.
            conn.sendall(update(corner) * 16)
            assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, 16, 8)
            conn.sendall(update(corner))
        if mode != "startup_timeout":
            conn.sendall(update(rect(8, 0, 8, 8, 0, stripe)))
            conn.sendall(update(rect(0, 0, 8, 8, 0, stripe)))
        # A redundant full request would arrive here ahead of the key.
        assert read(conn, 16) == b"".join(pack(">BBxxI", 4, down, 97) for down in (1, 0))
        return
    if mode == "transfer":
        from apple_transfer import transfer
        channel = Records(conn)
        assert handshake(conn, "mac", 16, 8, commands={8, 18, 23, 31, 33, 34}, channel=channel)
        assert setup(channel, mode)
        stream = zlib.compressobj()
        data = stream.compress(bytes(512)) + stream.flush(zlib.Z_SYNC_FLUSH)
        channel.send_record(update(display_layout(14, 16, 8), rect(0, 0, 16, 8, 6, counted(data))))
        assert read(channel, 10) == pack(">BB4H", 3, 1, 0, 0, 16, 8)
        return transfer(channel, Path(folder))
    if mode == "display_mirror":
        peer = desktop(conn, mode, {8, 9, 13, 33})

        def mirrored(w, h, factor):
            # Only the primary reports the new transmission scale.
            screens = display_layout(0xffffffff, w, h, factor, pixels=(2560, 1440), monitors=1, mirror_factor=1)
            peer.sendall(update(screens, rect(0, 0, 8, 8, 0, bytes(256))))
            assert read(peer, 10) == pack(">BB4H", 3, 0, 0, 0, w, h)
            assert read(peer, 16) == pushing(w, h)

        mirrored(2560, 1440, 1)
        assert read(peer, 10) == pack(">Bxd", 8, .5)
        mirrored(1280, 720, .5)
        assert read(peer, 6) == pack(">BBHH", 5, 0, 200, 200)
        assert read(peer, 10) == pack(">Bxd", 8, 1)
        mirrored(2560, 1440, 1)
        return
    if mode == "display":
        conn = desktop(conn, mode, {8, 9, 13, 33})

        def show(screen, w, h, factor):
            conn.sendall(update(display_layout(screen, w, h, factor),
                                rect(0, 0, 8, 8, 0, bytes(256))))
            if screen == 42 and w == 1920:
                assert read(conn, 10) == pack(">Bxd", 8, 2 / 3)
            assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, w, h)
            assert read(conn, 16) == pushing(w, h)

        show(0xffffffff, 3840, 1080, 1)
        assert read(conn, 8) == pack(">BxxxI", 13, 42)
        show(42, 1920, 1080, 1)
        assert read(conn, 10) == pack(">Bxd", 8, 800 / 1920)
        assert read(conn, 6) == pack(">BBHH", 5, 0, 100, 100)
        show(42, 800, 450, 800 / 1920)
        assert read(conn, 6) == pack(">BBHH", 5, 0, 240, 240)
        assert read(conn, 6) == pack(">BBHH", 5, 0, 1919, 1079)
        for quality in ("full", "adaptive"):
            encodings(conn, quality)
            assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, 800, 450)
        # Switch in-session, then restore clarity without reconnecting.
        assert read(conn, 10) == pack(">Bxd", 8, 2 / 3)
        assert read(conn, 16) == pushing(800, 450)
        assert read(conn, 10) == pack(">Bxd", 8, 1.0)
        assert read(conn, 16) == pushing(800, 450)
        assert read(conn, 10) == pack(">Bxd", 8, 1.0)
        assert read(conn, 8) == pack(">BBxxI", 13, 1, 0)
        show(0xffffffff, 3840, 1080, 1)
        while conn.recv(4096):
            pass
        return
    if mode == "controls":
        return control(conn)
    if mode == "slow":
        channel = conn = desktop(conn, mode, {8, 9, 33})
        conn.send_record(layout(1920, 1080, 1))
        assert read(conn, 10) == pack(">Bxd", 8, 2 / 3)
        assert read(conn, 16) == pushing(1920, 1080)
        conn.send_record(layout(1280, 720, 2 / 3))
        assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, 1280, 720)
        assert read(conn, 16) == pushing(1280, 720)
        conn.send_record(update(rect(0, 0, 0, 0, 1011, counted(b"\x02" + bytes([1]) * 128))))
        for pattern in ("10101010", "01010101"):
            tile = "00000000" + pattern * 8
            body = adaptive(repeat(3, 3600), tile * 3600)
            conn.send_record(update(rect(0, 0, 480, 480, 1011, counted(body))), slow=True)
        assert read(conn, 10) == pack(">Bxd", 8, 0.5)
        assert read(conn, 16) == pushing(1280, 720, 20000)
        conn.send_record(layout(960, 540, 0.5))
        assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, 960, 540)
        assert read(conn, 16) == pushing(960, 540, 20000)
        conn.send_record(update(rect(0, 0, 8, 8, 1011, counted(adaptive("0000")))))
        while conn.recv(4096):
            pass
        return
    if mode in ("encrypted", "damaged", "bad_record"):
        channel = conn = desktop(conn, mode, {10, 16, 31, 33})
        if mode == "bad_record":
            channel.sock.sendall(pack(">H", 31))
            assert not channel.recv(1)
            return
        if mode == "damaged":
            channel.send_record(update(), corrupt=True)
            assert not channel.recv(1)
            return
    else:
        conn = desktop(conn, mode, {10, 31, 33})
    if mode == "corrupt":
        conn.sendall(update(rect(0, 0, 0, 0, 1011, pack(">I", 0xffffffff))))
        assert not conn.recv(1)
        return
    stream = zlib.compressobj()

    def lossless(pixels):
        return counted(stream.compress(pixels) + stream.flush(zlib.Z_SYNC_FLUSH))

    if mode == "full":
        first = rect(0, 0, 16, 8, 6, lossless(b"\xff" * 512))
        second = rect(0, 0, 8, 8, 6, lossless(bytes(256)))
    else:
        # A table-only update is not an image or a successful login.
        conn.sendall(update(rect(0, 0, 0, 0, 1011, counted(b"\x02" + bytes([1]) * 128))))
        assert read(conn, 10)[0] == 3
        first = rect(0, 0, 16, 8, 1011, counted(adaptive("00010000")))
        second = rect(0, 0, 8, 8, 1011, counted(adaptive("0110", "0" * 72)))
    pointer = zlib.compress(b"\x00\x00\xff\xff" * 4 + bytes([255, 127, 64, 0]))
    shape = rect(1, 0, 2, 2, 1104, pack(">I", 7) + counted(pointer))
    payload = update(rect(0, 0, 0, 0, 1100), shape, first)
    for cut in (3, 11, 5, 20, 1):
        conn.sendall(payload[:cut])
        payload = payload[cut:]
        time.sleep(.01)
    conn.sendall(payload)
    assert read(conn, 10)[0] == 3
    if mode == "encrypted":
        for button in (1, 0):
            click = read(conn, 18)
            assert click[:2] == bytes([16, 5])
            plain = aes(conn.key, click[2:], decrypt=True)
            assert plain[10:] == pack(">BBHH", 255, button, 4, 3)
    assert read(conn, 16) == b"".join(pack(">BBxxI", 4, down, 97) for down in (1, 0))
    conn.sendall(update(rect(0, 0, 8, 8, -223), rect(0, 0, 0, 0, 1104, pack(">II", 7, 0)),
                        second, rect(0, 0, 0, 0, -224)))
    while conn.recv(4096):
        pass


if __name__ == "__main__":
    with closing(listener()) as server, TemporaryDirectory() as folder:
        if sys.argv[2] == "recover":
            (Path(folder) / "proof.txt").write_bytes(b"sent once")
        proc = subprocess.Popen([str(Path(sys.argv[1]).resolve()), str(server.getsockname()[1]), sys.argv[2]],
                                cwd=folder if sys.argv[2] in ("transfer", "recover") else None)
        try:
            with closing(server.accept()[0]) as peer:
                exercise(peer, sys.argv[2], folder)
            assert proc.wait(timeout=9) == 0
            if sys.argv[2] == "transfer":
                root = Path(folder)
                assert {p.name for p in root.iterdir()} == {
                    "A B.bin", "new.bin", "empty.bin", "late.bin", "Project", "large"}
                assert (root / "Project" / "子目录" / "empty").is_dir()
                assert (root / "Project" / "zero").read_bytes() == b""
                assert (root / "Project" / "子目录" / "a.txt").read_bytes() == b"hello"
                assert len(list((root / "large").iterdir())) == 257
                assert (root / "late.bin").read_bytes() == b"original"
                assert (root / "new.bin").read_bytes() == b"new"
                assert (root / "empty.bin").stat().st_size == 0
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
