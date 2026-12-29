"""Qt client against the same encrypted, loopback-only synthetic Mac as Windows."""
from contextlib import closing
from pathlib import Path
from struct import pack, unpack
import zlib
import subprocess
import sys
from tempfile import TemporaryDirectory

from apple_desktop import display_layout
from apple_peer import archive, field, message, reply, request
from loopback import read, events, listener, rect, secure_desktop, update


def desktop(sock):
    sock.settimeout(8)
    conn = secure_desktop(sock, "mac", 640, 360, commands={13, 31, 33, 34}, clipboard=True)
    blue = b"\xff\x52\x21\x00"

    def picture(screen):
        color = blue if screen == 14 else b"\x33\x55\xaa\x00"
        return update(display_layout(screen, 640, 360, pixels=(640, 360)),
                      rect(0, 0, 640, 360, 0, color * (640 * 360)))

    conn.sendall(picture(14))
    stream = events(conn)
    received = []
    for event in stream:
        if event[0] == "request" or event[0] == "pointer" and not received and not event[1]:
            continue
        received.append(event)
        if len(received) == 6:
            break
    assert received[:2] == [("pointer", 1, 320, 180), ("pointer", 0, 320, 180)], received
    assert received[2:] == [("key", 1, 0xffeb), ("key", 1, 97), ("key", 0, 97),
                            ("key", 0, 0xffeb)], received
    for char in "中文":
        for down in (1, 0):
            assert message(conn) == ("key", down, 0x01000000 | ord(char))
    conn.sendall(reply(request(conn), "Mac 中文🙂"))
    assert message(conn) == ("send", archive("Linux 中文🙂"))
    conn.sendall(reply(request(conn), "Linux 中文🙂"))
    assert message(conn) == ("key", 1, 0xffeb)
    assert message(conn) == ("send", archive("Linux 中文🙂"))
    conn.sendall(reply(request(conn), "Linux 中文🙂"))
    keys = [message(conn) for _ in range(5)]
    assert keys == [("key", 0, 0xffeb), ("key", 1, 0xffeb), ("key", 1, 118),
                    ("key", 0, 118), ("key", 0, 0xffeb)], keys
    assert message(conn) == ("key", 1, 0xffeb)
    assert message(conn) == ("send", archive("Linux 中文🙂"))
    token = request(conn)
    # Signal that the write is on the wire. The client then loses focus
    # with Command held, releasing it before we acknowledge the write.
    conn.sendall(update(rect(304, 164, 32, 32, 0, b"\x55\xaa\x33\x00" * 1024)))
    assert message(conn) == ("key", 0, 0xffeb)
    conn.sendall(reply(token, "Linux 中文🙂") + update(rect(304, 164, 32, 32, 0, blue * 1024)))
    # A focus change must have invalidated the pending paste.
    assert message(conn) == ("key", 1, 122)
    assert message(conn) == ("key", 0, 122)
    assert message(conn) == ("key", 1, 0xffeb)
    conn.sendall(reply(request(conn), "previous"))
    assert [message(conn) for _ in range(3)] == [
        ("key", 1, 99), ("key", 0, 99), ("key", 0, 0xffeb)]
    conn.sendall(reply(request(conn), "Mac copy"))
    # A delayed reread must not fetch the new display's selection.
    assert message(conn) == ("key", 1, 0xffeb)
    before = request(conn)
    assert [message(conn) for _ in range(3)] == [
        ("key", 1, 99), ("key", 0, 99), ("key", 0, 0xffeb)]
    conn.sendall(reply(before, "before switch") + picture(42))
    # The selection did not change. Never replace newer local text with the old pasteboard.
    event = message(conn)
    assert event == ("key", 1, 0xffeb), event
    conn.sendall(reply(request(conn), "unchanged"))
    assert [message(conn) for _ in range(3)] == [
        ("key", 1, 99), ("key", 0, 99), ("key", 0, 0xffeb)]
    for _ in range(2):
        conn.sendall(reply(request(conn), "unchanged"))
    # A rebound copy action must issue its own Command+C without a physical Ctrl.
    conn.sendall(reply(request(conn), "before"))
    assert [message(conn) for _ in range(4)] == [
        ("key", 1, 0xffeb), ("key", 1, 99), ("key", 0, 99), ("key", 0, 0xffeb)]
    conn.sendall(reply(request(conn), "custom copy"))
    # An invalid "before" value cannot establish that a later copy is new.
    conn.sendall(reply(request(conn), "bad\x00text"))
    assert [message(conn) for _ in range(4)] == [
        ("key", 1, 0xffeb), ("key", 1, 99), ("key", 0, 99), ("key", 0, 0xffeb)]
    # Manual sharing must still pass Command+V through without a clipboard write.
    assert [message(conn) for _ in range(4)] == [
        ("key", 1, 0xffeb), ("key", 1, 118), ("key", 0, 118), ("key", 0, 0xffeb)]
    # A failed Finder copy must never offer an earlier selection as a new one.
    conn.sendall(reply(request(conn), "previous"))
    assert [message(conn) for _ in range(4)] == [
        ("key", 1, 0xffeb), ("key", 1, 99), ("key", 0, 99), ("key", 0, 0xffeb)]
    conn.sendall(reply(request(conn), "previous"))
    kind, raw = message(conn)
    header = pack(">I", 1) + field(b"public.png") + bytes(8)
    assert kind == "send" and raw.startswith(header)
    assert unpack(">I", raw[len(header):len(header)+4])[0] == len(raw)-len(header)-4
    assert raw[len(header)+4:].startswith(b"\x89PNG\r\n\x1a\n")
    for _ in range(2):
        compressed = zlib.compress(raw)
        conn.sendall(pack(">BxxxIII", 31, request(conn), len(raw), len(compressed)) + compressed)
    token = request(conn)
    import time
    time.sleep(.12)
    conn.sendall(reply(token, "older remote selection"))
    assert message(conn) == ("key", 1, 0xffeb)
    assert message(conn) == ("key", 0, 0xffeb)

    def receive(code):
        kind, n, version, action, number = unpack(">HIHHI", read(conn, 14))
        assert (kind, version, action) == (0x2200, 1, code)
        return number, read(conn, n - 8)

    def packet(code, tx, data):
        return pack(">HIHHI", 0x2200, 8 + len(data), 1, code, tx) + data

    tx, target = receive(2)
    assert target.endswith(b"~/Documents\0")
    _, summary = receive(100)
    _, item = receive(101)
    assert item.endswith("核对.txt\0".encode())
    assert receive(102) == (tx, field(b"hello"))
    assert receive(104) == (tx, bytes(4))
    conn.sendall(packet(200, tx, bytes(2)))
    assert message(conn) == ("key", 1, 0xffeb)
    conn.sendall(reply(request(conn), "previous"))
    assert [message(conn) for _ in range(3)] == [
        ("key", 1, 99), ("key", 0, 99), ("key", 0, 0xffeb)]
    raw = pack(">I", 1) + field(b"public.file-url") + bytes(8) + field("file:///Users/demo/核对.txt".encode())
    conn.sendall(pack(">III", 0x1f000000, request(conn), len(raw)) + field(zlib.compress(raw)))
    tx, request_data = receive(1)
    assert request_data.endswith("/Users/demo/核对.txt\0".encode())
    conn.sendall(packet(100, tx, summary) + packet(101, tx, item) +
                 packet(102, tx, field(b"hello")) + packet(104, tx, bytes(4)))
    while conn.recv(256):
        pass


if __name__ == "__main__":
    with TemporaryDirectory() as folder, closing(listener()) as server:
        import os
        env = dict(os.environ, XDG_CONFIG_HOME=folder, XDG_CACHE_HOME=folder)
        proc = subprocess.Popen([sys.argv[1], str(server.getsockname()[1]), str(Path.cwd())], env=env)
        try:
            with closing(server.accept()[0]) as peer:
                desktop(peer)
            assert proc.wait(timeout=8) == 0
        finally:
            try:
                proc.wait(timeout=1)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
