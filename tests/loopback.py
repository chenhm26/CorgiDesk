"""A private, synthetic Mac screen sharing peer. All addresses and credentials are test fixtures."""
import socket
import subprocess
import sys
import time
import zlib
from contextlib import closing
from struct import pack, unpack


def read(conn, n):
    result = bytearray()
    while len(result) < n:
        block = conn.recv(n - len(result))
        if not block:
            raise EOFError("Viewer disconnected early")
        result.extend(block)
    return bytes(result)


def handshake(conn, mode, width, height, *, commands=(33,), select=False,
              clipboard=True, channel=None):
    conn.settimeout(6)
    if mode == "cancel":
        assert not conn.recv(1)
        return False
    if mode in ("standard", "legacy"):
        conn.sendall(b"RFB 003.008\n" if mode == "standard" else b"RFB 003.888\n")
        assert not conn.recv(1), "Non-Apple greeting must be rejected before login"
        return False
    conn.sendall(b"RFB 003.")
    conn.sendall(b"889\n")
    assert read(conn, 12) == b"RFB 003.889\n"
    if mode in ("unsupported", "password_only"):
        conn.sendall(bytes([1, 2 if mode == "password_only" else 1]))
        assert not conn.recv(1)
        return False
    # Offer password-only auth first. The viewer must select the Mac account.
    conn.sendall(bytes([3, 2, 1, 30]))
    assert read(conn, 1)[0] == 30
    # Fixed public DH group for the mock handshake only. Never record credentials.
    prime = bytes.fromhex(
        "FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD1"
        "29024E088A67CC74020BBEA63B139B22514A08798E3404DD"
        "EF9519B3CD3A431B302B0A6DF25F14374FE1356D6D51C245"
        "E485B576625E7EC6F44C42E9A637ED6B0BFF5CB6F406B7ED"
        "EE386BFB5A899FA5AE9F24117C4B1FE649286651ECE65381"
        "FFFFFFFFFFFFFFFF")
    conn.sendall(pack(">HH", 2, len(prime)) + prime + (4).to_bytes(len(prime), "big"))
    response = read(conn, 128 + len(prime))
    if channel:
        channel.login(prime, response)
    if mode == "denied":
        conn.sendall(pack(">II", 1, 4) + b"test")
        return False
    conn.sendall(bytes(4))
    assert read(conn, 1) == b"\x81"
    fmt = pack(">4B3H3B3x", 32, 24, 0, 1, 255, 255, 255, 16, 8, 0)
    name = b"Test"
    if mode != "no_extensions":
        bitmap = bytearray(16)
        for command in (() if mode == "empty_commands" else commands):
            bitmap[command // 8] |= 0x80 >> (command % 8)
        name = pack(">xxI", 0x54 if select else 0x52) + bitmap + b"Test"
    init = pack(">HH", width, height) + fmt + pack(">I", len(name)) + name
    conn.sendall(init[:25])
    conn.sendall(init[25:])
    if mode == "no_encryption":
        assert not conn.recv(1), "A Mac without encryption must not receive viewer or clipboard capabilities"
        return False
    if mode in ("no_extensions", "empty_commands"):
        assert not conn.recv(1), "A greeting alone cannot enable desktop sharing"
        return False
    if select:
        conn.sendall(pack(">HHII64s", 74, 1, 7, 0, b"demo"))
        assert read(conn, 2) == pack(">H", 72)
        share = read(conn, 72)
        assert share[:8] == pack(">HIH", 1, 0, 0x0100)
        assert share[8:] == pack(">64s", b"CorgiDesk")
        conn.sendall(pack(">HHB77x", 80, 1, 0))
    if mode == "oversize":
        assert not conn.recv(1), "Invalid dimensions must abort before viewer setup"
        return False
    if 33 in commands:
        assert read(conn, 4) == pack(">BBH", 33, 0, 62)
        info = read(conn, 62)
        assert info[:2] == pack(">H", 1)
        assert info[-32] == 0xa0  # Desktop and bell only, no legacy clipboard.
        assert bool(info[-29] & 1) == (31 in commands and clipboard)
        assert bool(info[-29] & 2) == (sys.platform == "win32" and {16, 18, 31, 32, 34} <= set(commands) and clipboard)
        assert not (info[-28] & 0x80)  # No automatic drag capability.
        assert bool(info[-28] & 0x20) == (sys.platform == "win32" and {18, 31, 34} <= set(commands) and clipboard)
    if 10 in commands:
        assert read(conn, 4) == bytes.fromhex("0a000001")
    if mode == "bad_encryption":
        assert read(conn, 20) == bytes.fromhex("1200000100010001000000011200000200010000")
        conn.sendall(update(rect(0, 0, 0, 0, 0, bytes(36))))  # Wrong encryption response.
        assert not conn.recv(1), "Invalid encryption setup must never start a desktop"
        return False
    assert channel and 18 in commands
    channel.activate()
    return True


def secure_desktop(sock, mode, width, height, *, commands=(33,), select=False,
                   clipboard=False, username=b"desktop", password=b"test"):
    from apple_records import Records
    conn = Records(sock, username, password)
    if not handshake(sock, mode, width, height, commands=set(commands) | {18},
                     select=select, clipboard=clipboard, channel=conn):
        return None
    assert read(conn, 20) == pack(">Bxxx4B3H3B3x", 0, 32, 24, 0, 1, 255, 255, 255, 16, 8, 0)
    kind, count = unpack(">BxH", read(conn, 4))
    assert kind == 2
    encodings = unpack(">" + "i" * count, read(conn, count * 4))
    assert {0, 6, 1104, 1105, -223} <= set(encodings)
    assert not {1, 5, 7, 16} & set(encodings)
    assert (1011 in encodings) == (mode != "lan")
    if mode != "lan":
        assert encodings.index(1011) < encodings.index(6)
    assert read(conn, 10) == pack(">BB4H", 3, 0, 0, 0, width, height)
    return conn


def rect(x, y, width, height, encoding, pixels=b""):
    return pack(">HHHHi", x, y, width, height, encoding) + pixels


def update(*rects):
    return pack(">BxH", 0, len(rects)) + b"".join(rects)


def events(conn):
    while True:
        msg = read(conn, 1)[0]
        if msg == 3:
            read(conn, 9)
            yield ("request",)
        elif msg == 5:
            yield ("pointer", *unpack(">BHH", read(conn, 5)))
        elif msg == 4:
            yield ("key", *unpack(">BxxI", read(conn, 7)))
        else:
            raise RuntimeError(f"Unexpected client message {msg}")


def test_peer(conn, mode):
    if mode in ("no_encryption", "bad_encryption"):
        commands = {31, 33, 34} if mode == "no_encryption" else {18, 31, 33, 34}
        assert not handshake(conn, mode, 64, 32, commands=commands)
        return
    conn = secure_desktop(conn, mode, 32000 if mode == "oversize" else 64, 32, username=b"fixture")
    if not conn:
        return
    if mode in ("bad_bounds", "unknown", "unexpected_text"):
        if mode == "bad_bounds":
            conn.sendall(update(rect(63, 31, 2, 1, 0)))
        elif mode == "unknown":
            conn.sendall(update(rect(0, 0, 1, 1, 7)))
        else:
            conn.sendall(pack(">BxxxI", 3, 0))
        assert not conn.recv(1), "Unexpected input must not be accepted"
        return
    if mode == "raw":
        # More than 32 MiB must stream directly into the display, including partial rows.
        conn.sendall(update(rect(0, 0, 4096, 2160, -223), rect(0, 0, 4096, 2160, 0)))
        stripe = bytes.fromhex("12345600") * (4096 * 16)
        for _ in range(135):
            conn.sendall(stripe[:8191])
            conn.sendall(stripe[8191:])
        assert read(conn, 10) == pack(">BB4H", 3, 1, 0, 0, 4096, 2160)
        assert not conn.recv(1)
        return
    if mode == "mac":
        # Commands submitted after encryption but before the first picture
        # must not be replayed when the desktop appears.
        time.sleep(0.2)
    red = b"\x00\x00\xff\x00"
    green = b"\x00\xff\x00\x00"
    blue = b"\xff\x00\x00\x00"
    shape = zlib.compress(red * 4 + bytes([255, 0, 0, 255]))
    payload = update(rect(1, 1, 2, 2, 1104, pack(">II", 1, len(shape)) + shape),
                     rect(0, 0, 64, 32, 0, red * 2048),
                     rect(5, 4, 2, 2, 0, green * 4),
                     rect(6, 7, 2, 2, 0, green * 4))
    conn.sendall(payload[:87])
    time.sleep(0.01)
    conn.sendall(payload[87:])
    incoming = events(conn)
    expected = [("pointer", 1, 13, 21), ("pointer", 0, 13, 21),
                ("key", 1, 97), ("key", 0, 97)]
    for event in incoming:
        if event[0] != "request":
            assert event == expected.pop(0), event
        if not expected:
            break
    conn.sendall(update(rect(0, 0, 40, 20, -223)))
    conn.sendall(update(rect(0, 0, 40, 20, 0, blue * 800)))
    for event in incoming:
        if event[0] == "request":
            break
    time.sleep(0.05)
    conn.sock.shutdown(socket.SHUT_WR)
    while conn.recv(1024):
        pass


def listener():
    server = socket.socket()
    server.bind(("127.0.0.1", 0))
    server.settimeout(7)
    server.listen(1)
    return server


if __name__ == "__main__":
    with closing(listener()) as server:
        proc = subprocess.Popen([sys.argv[1], str(server.getsockname()[1]), sys.argv[2]])
        try:
            with closing(server.accept()[0]) as peer:
                test_peer(peer, sys.argv[2])
            assert proc.wait(timeout=8) == 0
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
