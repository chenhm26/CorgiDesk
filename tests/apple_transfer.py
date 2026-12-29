"""Encrypted clipboard and streamed files against a synthetic Mac."""
from struct import pack, unpack
import zlib
import sys
from loopback import read, rect, update


def dated(header, created=1_600_000_000, modified=1_700_000_000):
    # Mac UTCDateTime, including distinct creation and modification fractions.
    birth = ((created + 2_082_844_800) << 16) + 0x4000
    write = ((modified + 2_082_844_800) << 16) + 0xc000
    return header[:50] + pack(">5Q", birth, write, write, write, 0) + header[90:]


def check_dates(path, created=1_600_000_000, modified=1_700_000_000):
    info = path.stat()
    birth = info.st_birthtime_ns if hasattr(info, "st_birthtime_ns") else info.st_ctime_ns
    if sys.platform == "win32":
        assert birth == created * 10**9 + 250_000_000, (path, birth)
    assert info.st_mtime_ns == modified * 10**9 + 750_000_000, (path, info.st_mtime_ns)


def transfer(peer, folder):
    def field(data):
        return pack(">I", len(data)) + data

    def fetch(uti, content):
        op, number = unpack(">II", read(peer, 8))
        assert op == 0x0b000000
        raw = pack(">I", 1) + field(uti) + bytes(8) + field(content)
        peer.sendall(pack(">III", 0x1f000000, number, len(raw)) + field(zlib.compress(raw)))

    def message(cmd, tx, data):
        return b"\x22\0" + field(pack(">HHI", 1, cmd, tx) + data)

    def file_packet():
        kind, n, version, code, tx = unpack(">HIHHI", read(peer, 14))
        assert (kind, version) == (0x2200, 1)
        return code, tx, read(peer, n - 8)

    def uploaded(header):
        # Linux cannot set birth time. Supply the preserved mtime for both dates.
        if sys.platform == "win32":
            return header
        return header[:50] + header[58:66] + header[58:]

    def receive(cmd, data=None):
        if cmd == 101 and data is not None:
            data = uploaded(data)
        code, tx, body = file_packet()
        assert code == cmd
        if data is not None:
            assert body == data
        return tx, body

    def item(name, size):
        return pack(">B41xQ44xHIHH", 1, size, 0o100644, 126, len(name), 0) + name + b"\0"

    head, unused, size, n = unpack(">4I", read(peer, 16))
    raw = zlib.decompressobj().decompress(read(peer, n))
    assert head == 0x1f000000 and len(raw) == size and b"public.png" in raw
    fetch(b"public.png", b"png-payload")
    # Return an incompressible image across many records before the next pull.
    head, unused, size, n = unpack(">4I", read(peer, 16))
    assert head == 0x1f000000 and n > 1024 * 1024
    raw = zlib.decompressobj().decompress(read(peer, n))
    length = 1024 * 1024 + 32768
    prefix = pack(">I", 1) + field(b"public.png") + bytes(8) + pack(">I", length)
    assert raw.startswith(prefix) and len(raw) == size == len(prefix) + length
    fetch(b"public.png", raw[len(prefix):])
    fetch(b"public.tiff", b"tiff-payload")
    fetch(b"public.file-url", b"file:///Users/test/A%20B.bin")  # Ctrl+C
    fetch(b"public.file-url", b"file:///Users/test/A%20B.bin")  # manual receive
    path = b"/Users/test/A B.bin"
    request = pack(">IIH", 1, 0, len(path)) + path + b"\0"
    tx, _ = receive(1, request)
    def summary(size):
        return pack(">II5QI", 1, 0, size, size, 1, 0, 0, 0)

    total = 33 * 1024 * 1024 + 17
    # The real Mac included 263 bytes after the ordinary item's terminated name.
    header = dated(item(b"A B.bin", total)) + bytes([0xa5]) * 263
    peer.sendall(message(100, tx, summary(total)) + message(101, tx, header))
    compressor = zlib.compressobj()
    for offset in range(0, total, 65536):
        count = min(total - offset, 65536)
        raw = bytes([offset // 65536 % 251]) * count
        # A standalone first packet, followed by a stream spanning packets.
        data = zlib.compress(raw) if not offset else compressor.compress(raw) + compressor.flush(zlib.Z_SYNC_FLUSH)
        peer.send_record(message(103, tx, pack(">HI", 1, count) + field(data)))
    short = folder / "tail.bin"
    short.write_bytes(bytes(3 * 32768 + 17))
    peer.sendall(message(104, tx, bytes(4)))
    destination = bytes(8) + b"\0\x0b~/Downloads\0"
    # A delayed probe may arrive after the last short block but before the receipt.
    probe = pack(">BB4H", 3, 0, 0, 0, 1, 1)
    tx, _ = receive(2, destination)
    assert receive(100, summary(short.stat().st_size))[0] == tx
    assert receive(101)[1].endswith(b"tail.bin\0")
    for _ in range(3):
        assert receive(102, field(bytes(32768)))[0] == tx
    assert read(peer, 10) == probe
    assert receive(102, field(bytes(17)))[0] == tx
    assert receive(104, bytes(4))[0] == tx
    short.unlink()
    peer.sendall(update(rect(0, 0, 1, 1, 0, bytes(4))) + message(200, tx, bytes(2)))
    assert read(peer, 10) == pack(">BB4H", 3, 1, 0, 0, 16, 8)
    tx, _ = receive(2, destination)
    assert receive(100, summary(total))[0] == tx
    check_dates(folder / "A B.bin")
    assert receive(101, dated(item(b"A B.bin", total)))[0] == tx
    # Low bandwidth measures a small screen reply, never a file receipt.
    for offset in range(0, total, 32768):
        expected = bytes([offset // 65536 % 251]) * min(total - offset, 32768)
        assert receive(102, field(expected))[0] == tx
        if offset in (2 * 32768, 5 * 32768):
            assert read(peer, 10) == probe
        if offset in (3 * 32768, 6 * 32768):
            # Allow one extra block. Only the second reply actually changes the pixel.
            pixel = bytes(4) if offset == 3 * 32768 else b"\x34" * 4
            peer.send_record(update(rect(0, 0, 1, 1, 0, pixel)))
            assert read(peer, 10) == pack(">BB4H", 3, 1, 0, 0, 16, 8)
    receive(104, bytes(4))
    peer.sendall(message(200, tx, b"\0\0\0\x07A B.bin\0"))
    # The second upload is cancelled while paced. No stale chunk, success
    # trailer or replay may precede the next independent download.
    tx, _ = receive(2, destination)
    assert receive(100, summary(total))[0] == tx
    assert receive(101, dated(item(b"A B.bin", total)))[0] == tx
    blocks = 0
    while True:
        code, current, body = file_packet()
        assert current == tx
        if code == 5:
            assert not body and blocks >= 8
            break
        assert code == 102 and len(body) == 32772
        blocks += 1
        if blocks == 3:
            # A peer may coalesce the request. Upload must still progress.
            assert read(peer, 10) == probe
        if blocks == 4:
            # Input can bypass the pending probe even with no reply.
            assert read(peer, 16) == b"".join(pack(">BBxxI", 4, down, 97) for down in (1, 0))
    tx, _ = receive(1, request)
    # A file created after choosing the destination must survive the final rename.
    (folder / "late.bin").write_bytes(b"original")
    peer.sendall(message(100, tx, summary(3)) + message(101, tx, item(b"A B.bin", 3)) +
                 message(102, tx, field(b"new")) + message(104, tx, b""))
    assert receive(5, b"")[0] == tx
    tx, _ = receive(1, request)
    # Exercise the 48-bit seconds field beyond the 2040 low-word rollover.
    future = 2_250_000_000
    peer.sendall(message(100, tx, summary(0)) + message(101, tx, dated(item(b"A B.bin", 0), modified=future)) +
                 message(104, tx, b""))
    tx, _ = receive(2, destination)
    receive(100, summary(0))
    check_dates(folder / "empty.bin", modified=future)
    receive(101, dated(item(b"empty.bin", 0), modified=future))
    receive(104, bytes(4))
    peer.sendall(message(200, tx, bytes(2)))
    tx, _ = receive(1, request)
    peer.sendall(message(100, tx, pack(">II5QI", 1, 0, 2**40, 0, 1, 0, 0, 0)))
    receive(5, b"")
    tx, _ = receive(1, request)
    peer.sendall(message(100, tx, summary(70000)) + message(101, tx, item(b"../escape", 70000)))
    receive(5, b"")
    tx, _ = receive(1, request)
    # A longer header cannot hide a truncated name or missing terminator.
    for broken in (item(b"user.bin", 3)[:-2], item(b"user.bin", 3)[:-1] + b"X\0"):
        peer.sendall(message(100, tx, summary(3)) + message(101, tx, broken))
        receive(5, b"")
        tx, _ = receive(1, request)
    peer.sendall(message(100, tx, summary(3)) + message(101, tx, item(b"A B.bin", 3)) +
                 message(103, tx, pack(">HI", 1, 3) + field(zlib.compress(b"four"))))
    receive(5, b"")
    # Opted-in saves stop on a real press and a wheel event, not a move or release.
    tx, _ = receive(1, request)
    assert read(peer, 12) == pack(">BBHH", 5, 0, 2, 3) * 2
    assert receive(5, b"")[0] == tx
    assert read(peer, 12) == b"".join(pack(">BBHH", 5, btn, 2, 3) for btn in (1, 0))
    tx, _ = receive(1, request)
    assert receive(5, b"")[0] == tx
    event = read(peer, 58)
    assert event[:8] == bytes.fromhex("170000360001000b")
    assert unpack(">iii", event[26:38]) == (0, 40, 0)
    assert unpack(">HH", event[-4:]) == (4, 3)
    # Cancel in flight, then interleave the old response with the next operation.
    tx, _ = receive(1, request)
    partial = (message(100, tx, summary(70000)) + message(101, tx, item(b"A B.bin", 70000)) +
               message(102, tx, field(b"partial")))
    peer.sendall(partial + update(rect(0, 0, 1, 1, 0, bytes(4))))
    assert read(peer, 10) == pack(">BB4H", 3, 1, 0, 0, 16, 8)
    assert receive(5, b"")[0] == tx
    new_tx, _ = receive(1, request)
    assert new_tx != tx
    peer.sendall(message(104, tx, pack(">I", 1)))
    # A final regular filename may have no trailing NUL. A complete file's
    # end record may omit the status word.
    peer.sendall(message(100, new_tx, pack(">II5QI", 1, 0, 3, 3, 1, 0, 0, 0)))
    # Absent creation time and an unrepresentable modification time leave
    # the Windows defaults intact, without wrapping or losing the contents.
    incoming = item(b"A B.bin", 3)[:-1]
    peer.sendall(message(101, new_tx, incoming[:58] + b"\xff" * 8 + incoming[66:]))
    peer.sendall(message(102, new_tx, field(b"new")) + message(104, new_tx, b""))
    assert read(peer, 16) == b"".join(pack(">BBxxI", 4, down, 98) for down in (1, 0))
    # One encrypted transaction carries the complete tree in pre-order.
    def entry(name, depth, size=None, kind=None):
        name = name.encode()
        folder = size is None
        header = pack(">B41xQ40xHHHIHH", kind or (2 if folder else 1), size or 0,
                      16 if folder else 0, depth, 0o40755 if folder else 0o100644, 126,
                      len(name), 0)
        return dated(header + name + b"\0", modified=1_700_000_000 + depth)

    def tree(files, folders, size):
        return pack(">II5QI", 0, 0, size, size, files, 0, folders, 0)

    tx, next_path = receive(1)
    assert next_path.endswith(b"/Users/test/Project\0"), "Should not start a stopped batch's next item"
    frames = [message(100, tx, tree(3, 3, 10)), message(101, tx, entry("Project", 0)),
              message(101, tx, entry("子目录", 1)), message(101, tx, entry("empty", 2)),
              message(101, tx, entry("a.txt", 2, 5))]
    compressor = zlib.compressobj()
    for raw in [b"hello", b"hello"]:
        data = compressor.compress(raw) + compressor.flush(zlib.Z_SYNC_FLUSH)
        frames.append(message(103, tx, pack(">HI", 1, 5) + field(data)))
        if len(frames) == 6:
            frames += [message(101, tx, entry("zero", 1, 0)), message(101, tx, entry("b.txt", 1, 5))]
    peer.sendall(b"".join(frames) + message(104, tx, bytes(4)))
    tx, _ = receive(2, destination)
    info = (folder / "new.bin").stat()
    birth = info.st_birthtime if hasattr(info, "st_birthtime") else info.st_ctime
    assert birth > 1_600_000_000 and info.st_mtime > 1_600_000_000
    assert receive(100, tree(3, 3, 10))[0] == tx
    made, parents = {}, []
    for _ in range(6):
        current, header = receive(101)
        assert current == tx
        kind, size, flags, depth, mode, magic, n, link = unpack(">B41xQ40xHHHIHH", header[:104])
        name = header[104:-1].decode()
        assert header == uploaded(entry(name, depth, None if kind == 2 else size))
        assert depth <= len(parents)
        parents = parents[:depth]
        rel = "/".join(parents + [name])
        check_dates(folder / rel, modified=1_700_000_000 + depth)
        if kind == 2:
            parents.append(name)
            made[rel] = None
        elif size:
            assert receive(102, field(b"hello"))[0] == tx
            made[rel] = size
        else:
            made[rel] = 0
    assert made == {"Project": None, "Project/子目录": None, "Project/子目录/empty": None,
                    "Project/子目录/a.txt": 5, "Project/zero": 0, "Project/b.txt": 5}
    assert receive(104, bytes(4))[0] == tx
    peer.sendall(message(200, tx, bytes(2)))

    # Refuse unsafe or incomplete trees, and remove staged descendants.
    root = entry("Project", 0)
    for extra in [
        [entry("..", 1, 0)], [entry("jump", 2, 0)], [entry("second", 0, 0)],
        [entry("a", 1, 0), entry("A", 1, 0)], [entry("LPT1.txt", 1, 0)],
        [entry("x", 1, 0), entry("child", 2, 0)], [entry("bad", 1, 0, kind=3)],
        [entry("a", 1, 0)], [entry("a", 1, 1)],
    ]:
        tx, _ = receive(1)
        peer.sendall(message(100, tx, tree(2, 1, 0)) + message(101, tx, root) +
                     b"".join(message(101, tx, v) for v in extra) + message(104, tx, b""))
        assert receive(5, b"")[0] == tx
        assert not (folder / "broken").exists() and not list(folder.glob("*.part"))

    # 256 is a selection limit, not the number of descendants.
    tx, _ = receive(1)
    peer.sendall(message(100, tx, tree(257, 1, 0)) + message(101, tx, root) +
                 b"".join(message(101, tx, entry(str(i), 1, 0)) for i in range(257)) +
                 message(104, tx, bytes(4)))
    # Disconnect after the first chunk. Nothing should remain on disk.
    tx, _ = receive(1, request)
    peer.sendall(message(100, tx, summary(70000)) + message(101, tx, item(b"A B.bin", 70000)) +
                 message(102, tx, field(b"partial")))
