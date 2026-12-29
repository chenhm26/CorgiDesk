"""A synthetic RFB 3.889 Mac. No system clipboard or real credentials."""
from contextlib import closing
from struct import pack, unpack
import subprocess
import sys
import time
import zlib

from loopback import listener, read, rect, secure_desktop, update

COMMANDS = {10, 11, 13, 21, 31, 33}
FRAME = update(rect(0, 0, 16, 16, 0, b"\x40\x30\x20\x00" * 256))
STATUS = pack(">BBHHH", 20, 0, 4, 1, 2)


def field(data):
    return pack(">I", len(data)) + data


def archive(text):
    return pack(">I", 1) + field(b"public.utf8-plain-text") + bytes(8) + field(text.encode())


def reply(token, text):
    data = archive(text)
    z = zlib.compressobj()
    body = z.compress(data) + z.flush(zlib.Z_SYNC_FLUSH)
    return pack(">BxxxIII", 31, token, len(data), len(body)) + body


def message(conn, *, include_mode=False):
    while True:
        kind = read(conn, 1)[0]
        if kind == 3:
            read(conn, 9)
        elif kind == 10:
            mode = read(conn, 3)
            assert mode in (b"\0\0\0", b"\0\0\1")
            if include_mode:
                return ("mode", mode[-1])
        elif kind == 5:
            read(conn, 5)
        elif kind == 4:
            return ("key", *unpack(">BxxI", read(conn, 7)))
        elif kind == 11:
            header = read(conn, 7)
            assert header[:3] == bytes(3)
            return ("fetch", unpack(">I", header[3:])[0])
        elif kind == 31:
            header = read(conn, 15)
            assert header[:7] == bytes(7)
            size, compressed = unpack(">II", header[7:])
            body = read(conn, compressed)
            z = zlib.decompressobj()
            raw = z.decompress(body)
            assert len(raw) == size and not z.eof and body.endswith(bytes.fromhex("0000ffff"))
            return ("send", raw)
        else:
            raise AssertionError(f"Unexpected message {kind}")


def request(conn):
    packet = message(conn)
    assert packet[0] == "fetch" and packet[1], ("Expected clipboard read", packet if packet[0] == "key" else packet[0])
    return packet[1]


def exercise(conn, mode):
    commands = COMMANDS - {31} if mode == "missing" else COMMANDS
    if mode == "account":
        commands = {31, 33}  # Older fetch command 11 may be absent from the bitmap.
    if mode in ("backlog", "typing"):
        commands = COMMANDS | {9}
    conn = secure_desktop(conn, "mac", 16, 16, commands=commands, select=mode == "selection",
                          clipboard=mode != "disabled")
    # A status notification is never an instruction to read the user's clipboard.
    conn.sendall(STATUS + FRAME)
    if mode == "superseded":
        for symbol in b"ab":
            assert message(conn) == ("key", 1, symbol)
            assert message(conn) == ("key", 0, symbol)
        conn.sendall(FRAME)
        conn.sendall(reply(request(conn), "latest only"))
        while conn.recv(1024):
            pass
        return
    if mode == "typing":
        from apple_desktop import pushing
        assert read(conn, 16) == pushing(16, 16)
        symbols = [0x1004e2d, ord("A"), 0x101f642, 0x1006587] * 1024
        symbols.insert(2051, 0xff51)
        expected = b"".join(pack(">BBxxI", 4, down, key) for key in symbols for down in (1, 0))
        assert read(conn, 16) == expected[:16], "first committed character was lost"
        assert read(conn, len(expected) - 16) == expected[16:], "typed characters out of order"
        conn.sendall(reply(request(conn), "in order"))
        while conn.recv(1024):
            pass
        return
    if mode == "backlog":
        from apple_desktop import pushing
        assert read(conn, 16) == pushing(16, 16)
        assert read(conn, 4) == bytes.fromhex("0a000000"), "view only was lost"
        assert read(conn, 16) == pushing(16, 16, 0xffffffff)
        assert read(conn, 10) == pack(">BB4H", 3, 1, 0, 0, 16, 16)
        assert read(conn, 16) == pushing(16, 16)
        assert read(conn, 4) == bytes.fromhex("0a000001")
        assert message(conn) == ("key", 1, ord('b'))
        assert message(conn) == ("key", 0, ord('b'))
        conn.sendall(reply(request(conn), "restored"))
        while conn.recv(1024):
            pass
        return
    if mode in ("missing", "disabled"):
        assert message(conn) == ("key", 1, 97)
        conn.sendall(FRAME)
        while conn.recv(1024):
            pass
        return
    token = request(conn)
    # Fragmented non-clipboard data includes the same byte values as native headers.
    frame = update(rect(0, 0, 1, 1, 0, b"\x1f\x14\x51\x00"),
                   rect(0, 0, 1, 1, 0, b"\x33\x22\x11\x00"))
    conn.sendall(frame[:16])
    time.sleep(0.02)
    conn.sendall(frame[16:] + reply(0, "unsolicited") + reply(token + 10, "old"))
    packet = reply(token, "Mac 中文🙂\r\n2")
    conn.sendall(packet[:9])
    time.sleep(0.02)
    conn.sendall(packet[9:20])
    time.sleep(0.02)
    conn.sendall(packet[20:])
    assert message(conn) == ("send", archive("Windows 窗口🙂\n3"))
    conn.sendall(reply(request(conn), "Windows 窗口🙂\n3"))
    assert message(conn) == ("send", archive("new"))
    conn.sendall(reply(request(conn), "stale"))
    token = request(conn)
    conn.sendall(pack(">BxxxIII", 31, token, 100, 3) + b"bad")
    token = request(conn)
    conn.sendall(pack(">BxxxIII", 31, token, 1 << 25, 3) + b"big")
    token = request(conn)
    conn.sendall(pack(">BxxxIII", 31, token, 0, 0))
    if mode == "encrypted":
        conn.sendall(reply(request(conn), "focus lost") + FRAME)
        conn.sendall(reply(request(conn), "unread") + FRAME)
        conn.sendall(reply(request(conn), "current"))
        stale = request(conn)
        conn.sendall(FRAME)
        while True:
            refresh = read(conn, 10)
            assert refresh[0] == 3
            if not refresh[1]:
                break
        conn.sendall(reply(stale, "late") + FRAME)
    old = request(conn)
    conn.sendall(FRAME)
    new = request(conn)
    assert old != new
    conn.sendall(reply(old, "cancelled") + reply(new, "after cancel"))
    assert message(conn) == ("key", 1, 97)
    conn.sendall(STATUS + reply(new, "duplicate") + FRAME)
    assert message(conn) == ("key", 0, 97)
    conn.sendall(pack(">BBHHH", 20, 0, 4, 1, 1))  # Local Mac user ends sharing.
    while conn.recv(1024):
        pass


if __name__ == "__main__":
    with closing(listener()) as server:
        proc = subprocess.Popen([sys.argv[1], str(server.getsockname()[1]), sys.argv[2]])
        try:
            with closing(server.accept()[0]) as conn:
                exercise(conn, sys.argv[2])
            assert proc.wait(timeout=8) == 0
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
