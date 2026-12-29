"""Check the Qt task list and its remote effects against a local encrypted peer."""
from contextlib import closing
from pathlib import Path
from struct import pack, unpack
from tempfile import TemporaryDirectory
import os
import subprocess
import sys

from apple_peer import field, message
from loopback import listener, read, rect, secure_desktop, update


def run(sock, scenario, folder):
    sock.settimeout(8)
    conn = secure_desktop(sock, "mac", 640, 360, commands={31, 33, 34}, clipboard=True,
                          username=b"other" if scenario == "foreign" else b"desktop")
    conn.sendall(update(rect(0, 0, 640, 360, 0, bytes(640 * 360 * 4))))

    def command():
        while True:
            first = conn.recv(1)
            if first == b"\x03":  # Requests for a fresh frame can arrive between files.
                read(conn, 9)
            elif first == b"\x05":
                assert read(conn, 5)[0] == 0, "Unexpected button press"
            elif first == b"\x0a":
                assert read(conn, 3) in (bytes(3), b"\0\0\1")
            else:
                return first

    def receive(code):
        kind, n, version, action, tx = unpack(">HIHHI", command() + read(conn, 13))
        assert (kind, version, action) == (0x2200, 1, code), (kind, version, action, code)
        return tx, read(conn, n - 8)

    def upload(name, acknowledge=True):
        tx, target = receive(2)
        assert target.endswith(b"~/Downloads\0")
        assert receive(100)[0] == tx
        assert receive(101)[1].endswith(name.encode() + b"\0")
        assert receive(102) == (tx, field(name.encode()))
        assert receive(104) == (tx, bytes(4))
        if acknowledge:
            conn.sendall(pack(">HIHHIxx", 0x2200, 10, 1, 200, tx))
        return tx

    def paste():
        assert message(conn) == ("key", 1, 0xffeb)
        assert message(conn) == ("key", 0, 0xffeb)

    if scenario == "history":
        for name in ("one.txt", "two.txt"):
            paste()
            upload(name)
        # The same encrypted connection must release a held key on detach
        # and accept fresh input after merging into the original window.
        assert message(conn) == ("key", 1, ord("b"))
        (Path(folder) / "held").touch()
        assert message(conn) == ("key", 0, ord("b"))
        (Path(folder) / "released").touch()
        assert message(conn) == ("key", 1, ord("c"))
        assert message(conn) == ("key", 0, ord("c"))
        (Path(folder) / "merged").touch()
    elif scenario == "cancel":
        paste()
        tx = upload("first.txt", False)
        (Path(folder) / "pending").touch()
        assert receive(5) == (tx, b"")
        # A late receipt for a canceled file must not complete the next file.
        conn.sendall(pack(">HIHHIxx", 0x2200, 10, 1, 200, tx))
        upload("last.txt")
    elif scenario == "retry":
        upload("first.txt")
    extra = command()
    assert not extra, (scenario, "Unexpected trailing command", extra.hex())


if __name__ == "__main__":
    with TemporaryDirectory() as folder, closing(listener()) as server:
        env = dict(os.environ, XDG_CONFIG_HOME=folder, XDG_CACHE_HOME=folder, HOME=folder)
        server.settimeout(6)
        proc = subprocess.Popen([sys.argv[1], str(server.getsockname()[1])], env=env, cwd=Path.cwd())
        try:
            for scenario in ("history", "cancel", "foreign", "retry"):
                with closing(server.accept()[0]) as peer:
                    run(peer, scenario, folder)
            assert proc.wait(6) == 0
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
