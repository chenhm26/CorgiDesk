"""Qt client against the same encrypted, loopback-only synthetic Mac as Windows."""
from contextlib import closing
from pathlib import Path
from struct import pack, unpack
import zlib
import subprocess
import sys
from tempfile import TemporaryDirectory

from apple_peer import archive, field, message, reply, request
from loopback import events, listener, rect, secure_desktop, update


def desktop(sock):
    sock.settimeout(8)
    conn = secure_desktop(sock, "mac", 640, 360, commands={31, 33, 34}, clipboard=True)
    blue = b"\xff\x52\x21\x00"
    conn.sendall(update(rect(0, 0, 640, 360, 0, blue * (640 * 360))))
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
    assert message(conn) == ("key", 0, 0xffeb)
    conn.sendall(reply(token, "Linux 中文🙂"))
    # A focus change must have invalidated the pending paste.
    assert message(conn) == ("key", 1, 122)
    assert message(conn) == ("key", 0, 122)
    assert [message(conn) for _ in range(4)] == [
        ("key", 1, 0xffeb), ("key", 1, 99), ("key", 0, 99), ("key", 0, 0xffeb)]
    conn.sendall(reply(request(conn), "Mac copy"))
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
