"""Exercise slow DCT records and independent replies on the same connection."""
import time

from apple_desktop import adaptive, counted, pushing, repeat
from dct_adaptation_ui import slow_dct
from loopback import read, rect, update


def check_split_replies(channel, sock, incremental, tile, width, height):
    # A round trip keeps the total rate below the recovery threshold.
    data = adaptive(repeat(3, 7000), tile * 7000)
    picture = update(rect(0, 0, 800, 560, 1011, counted(data)))
    assert 32768 < len(picture) <= 65535

    def reply(prefix=b"", suffix=b"", delayed=False):
        boundary = 32768 - len(prefix)
        head = channel.record(prefix + picture[:boundary])
        tail = channel.record(picture[boundary:] + suffix)
        time.sleep(.100)
        sock.sendall(head[:2048])
        time.sleep(.006)
        if delayed:
            sock.sendall(head[2048:])
            time.sleep(.045)
            sock.sendall(tail)
        else:
            sock.sendall(head[2048:] + tail)

    # Neither end may share a record with a Bell. Also ensure a fast
    # first record cannot hide the slow second half of an update.
    for kind in ({"prefix": b"\x02"}, {"suffix": b"\x02"}, {"delayed": True}):
        for _ in range(24):
            reply(**kind)
            assert read(channel, 10) == incremental, ("Premature recovery", kind)

    for i in range(52):
        reply()
        kind = read(channel, 1)
        if kind == b"\x09":
            # Two windows with at least four measured replies in each.
            assert i >= 7, "Resumed without enough independent measurements"
            packet = kind + read(channel, 15)
            assert packet == pushing(width, height), packet
            return
        assert kind + read(channel, 9) == incremental
    raise AssertionError("Fast replies split across records did not restore push")


if __name__ == "__main__":
    for virtual in (False, True):
        slow_dct(virtual, partial="buffered", after_pause=check_split_replies)
