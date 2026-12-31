"""Local Screen Sharing media peer with synthetic 64x48 video and AAC-ELD."""
from contextlib import closing
from base64 import b64decode
from hashlib import sha1
from struct import pack, unpack
import hmac
import os
import plistlib
import select
import socket
import subprocess
import sys
import zlib

from loopback import handshake, read, rect, update
from apple_records import Records, aes
from apple_desktop import layout, pushing


def protect(key, label, ssrc, sequence, payload):
    def xor(k, iv, data):
        raw = b"".join(aes(k, (iv + i).to_bytes(16, "big")) for i in range((len(data) + 15) // 16))
        return bytes(a ^ b for a, b in zip(data, raw))

    def derive(n, length):
        return xor(key[:32], (int.from_bytes(key[32:], "big") ^ (n << 48)) << 16, bytes(length))

    iv = (int.from_bytes(derive(label + 2, 14), "big") << 16) ^ (ssrc << 64) ^ (sequence << 16)
    return xor(derive(label, 32), iv, payload), derive(label + 1, 20)


def send(sock, peer, master, pt, seq, payload, last=True, corrupt=False, timestamp=48000):
    ssrc = 0x14253647
    header = pack(">BBHII", 0x90, pt + 128 * last, seq & 65535, timestamp, ssrc)
    header += pack(">HHI", 0x9301, 1, 0x30001)
    cipher, auth = protect(master, 0, ssrc, seq, payload)
    tag = hmac.digest(auth, header + cipher + pack(">I", seq >> 16), sha1)[:10]
    sock.sendto(header + cipher + (bytes(10) if corrupt else tag), peer)


def receive_report(sock, master):
    sock.settimeout(4)
    packet, addr = sock.recvfrom(4096)
    assert packet[:4] == bytes.fromhex("80c90001")
    _, auth = protect(master, 3, 0, 0, b"")
    assert hmac.compare_digest(hmac.digest(auth, packet[:-10], sha1)[:10], packet[-10:])
    return addr


def send_report(sock, peer, master, index):
    # An empty receiver report keeps the track alive without adding decoded frames.
    _, auth = protect(master, 3, 0, 0, b"")
    report = pack(">III", 0x80c90001, 0x14253647, 0x80000000 | index)
    sock.sendto(report + hmac.digest(auth, report, sha1)[:10], peer)


def picture(avc):
    # Generated with x264 / x265, no B frames. Exercise AP and fragmented IDRs.
    if avc:
        sps = bytes.fromhex("6764000aacb208f60220000003002000000651e244c9")
        pps = bytes.fromhex("68ebc3cb22c0")
        config = bytes.fromhex("0164000affe1") + pack(">H", len(sps)) + sps + b"\1" + pack(">H", len(pps)) + pps
        description = b"\x92\0\0\0avc1" + pack(">I", len(config) + 8) + b"avcC" + config
        idr = bytes.fromhex("888404bffee8c9fccb2b2fe3d437b34629b349a71cc23d1d23feb907664bc821c162c1")
        return [description, b"\x7c\x85" + idr[:8], b"\x7c\x45" + idr[8:]]
    # x265 RExt, 8-bit full-range BT.709, i444, with a matching predicted frame below.
    parameter_sets = ["40010c01ffff0408000003009e0800000300001eba0240",
                      "4201010408000003009e0800000300001e90041062cb7494985cdc0808041000003e800007530080",
                      "4401c07030601120"]
    aggregate = b"\x60\1"
    for data in map(bytes.fromhex, parameter_sets):
        aggregate += pack(">H", len(data)) + data
    idr = bytes.fromhex("ade0c7a7ffaae3ffa79697825492316a0df0")
    return [aggregate, b"\x62\1\x94" + idr[:8], b"\x62\1\x54" + idr[8:]]


def hevc_444(executable):
    packets = picture(False)
    aggregate = packets[0]
    offset = 4 + unpack(">H", aggregate[2:4])[0]
    n = unpack(">H", aggregate[offset:offset + 2])[0]
    sps = aggregate[offset + 2:offset + 2 + n]
    assert sps[:2] == b"\x42\x01"
    rbsp = sps[2:].replace(b"\0\0\3", b"\0\0")
    # This fixture has no sublayers. After profile_tier_level, ue(0) then ue(3)
    # encode the SPS id and chroma_format_idc (4:4:4) as 1 00100.
    assert not (rbsp[0] & 14) and rbsp[13] >> 2 == 0b100100
    subprocess.run([executable, *(p.hex() for p in packets)], check=True)


def reordered_video(video, peer, key):
    # x264, 2 B frames, 64x48 red. Only the first access unit is an IDR.
    params = [bytes.fromhex(x) for x in ("6764000aacd9447a6e04040280000003008000001e078912cb", "68ef8fcb",
                                         "6588840033ffd2781eefa4f328c0e5eee28f3c95cf0b3b813a8331094f529c8ba74374f7bc71")]
    initial = b"\x78" + b"".join(pack(">H", len(nal)) + nal for nal in params)
    send(video, peer, key, 123, 1, initial)
    samples = ("419a231d18867ffe9efc80", "419e414215ff14b1", "019e624427ff1810",
               "419a66344e8c433ffe9efc81", "419e8445112c2bff14b1", "019ea54427ff1811")
    # Two independently reversed pairs should widen the reorder window without
    # breaking B-frame decoding or forcing a keyframe.
    for i in (2, 1, 4, 3, 5, 6):
        send(video, peer, key, 123, 1 + i, bytes.fromhex(samples[i - 1]), timestamp=48000 + i * 800)
    video.settimeout(0.2)
    try:
        for _ in range(32):
            assert video.recv(1500)[:4] != bytes.fromhex("81ce0002"), "Unnecessary keyframe request"
    except socket.timeout:
        return


def display_request(rfb, dynamic=True, expected_hz=None):
    kind, n = unpack(">HH", read(rfb, 4))
    assert (kind, n) == (0x1d00, 192), (kind, n)
    body = read(rfb, n)
    assert body[:10] == pack(">HHIH", 1, 1, 0, 184)
    assert body[130:138] == pack(">II", int(dynamic), 4)
    assert body[146:164] == pack(">IIIIH", 3840, 2160, 0, 0, 1)
    w, h, lw, lh, fps, flags = unpack(">IIIIdI", body[164:])
    assert fps >= 60 and not flags, (fps, flags)
    if expected_hz is not None:
        assert fps == expected_hz, (fps, expected_hz)
    return w, h, lw, lh


def display_layout(w, h, lw, lh):
    data = pack(">5HIIHddI8HII12x", 5, lw, lh, w, h, 0xffffffff, 4, 1, w / lw, 1.0, 50,
                0, 0, lh, lw, 0, 0, h, w, 1, 0)
    return update(rect(0, 0, 0, 0, 1105, pack(">H", len(data)) + data))


def compact_layout(w, h, lw, lh, header_only=False):
    data = pack(">5H", 5, lw, lh, w, h)
    if not header_only:
        data += pack(">IIH", 0xffffffff, 4, 0)
    return update(rect(0, 0, 0, 0, 1105, pack(">H", len(data)) + data))


def renegotiate(rfb, layout_message, previous, reply, encodings):
    rfb.sendall(layout_message)
    assert read(rfb, 20)[4:6] == b"\x20\x20"
    assert read(rfb, 16) == pushing(1, 1, 1000000)
    head = read(rfb, 4)
    assert head[:2] == b"\x1c\0", head
    offer = head + read(rfb, unpack(">H", head[2:])[0])
    offset = 128 + unpack(">H", offer[10:12])[0]
    key = offer[offset + 46:offset + 92]
    assert previous != key
    reply(pack(">H6xHHH4x", 2, 1, 1, 0) + b"AV")
    encodings()
    return key


def resize_video(rfb, video, peer, key, reply, encodings, compact, hz):
    # One synthetic red x264 IDR at 800x600, including SPS/PPS. Height has
    # macroblock padding. No FFmpeg installation is needed by the viewer or tests.
    red = b64decode("eAAXZ2QQH6y4GQJvy4CIAAADAAgAAAMB4CAABmjuDxMhMACQZYiEBXOf/uzPfgU2aOYvw/FFc458deOY06aG"
                    "eK6v9N6hcRjDjyW4AAADAAADAAADAALjFY5S0e9k0PygAAADALyAGbAbIC3gYAEhAtQJ8DCAuAPIEkBigAAAA"
                    "wAAAwAAAwAAAwAAAwAAAwAAAwAAAwAAAwAAAwAAAwAAAwAAAwAAAwAAAwAAAwAAAwAAAwGz")
    for request, actual in [((800, 600, 400, 300), (800, 600, 400, 300)),
                            ((640, 480, 640, 480), (64, 48, 64, 48))]:
        assert display_request(rfb, expected_hz=hz) == request
        message = compact_layout(*actual) if compact else display_layout(*actual)
        previous, key = key, renegotiate(rfb, message, key, reply, encodings)
        send(video, peer, previous, 123, 1, red)
        if actual[0] == 800:
            send(video, peer, key, 123, 1, red)
            assert read(rfb, 6) == pack(">BBHH", 5, 0, 799, 599)
            # Neither an outstanding resize nor stale frame coordinates may send a drag.
            # The confirmed Retina frame uses backing pixels, including the last one.
            def pointer(flags, mask):
                event = read(rfb, 18)
                assert event[:2] == bytes([16, flags])
                assert aes(rfb.key, event[2:], decrypt=True)[10:] == pack(">BBHH", 255, mask, 799, 599)
            pointer(0, 0)
            msg, token, raw, length = unpack(">IIII", read(rfb, 16))
            assert msg == 0x20000000 and token and raw == len(zlib.decompress(read(rfb, length)))
            pointer(3, 1)
            pointer(3, 0)
            path = b"/Users/demo/Test"
            rfb.sendall(pack(">III", 0x1e000000, token, len(path)) + path)
        else:
            for index, unit in enumerate(picture(True)):
                send(video, peer, key, 123, index + 1, unit, index == 2)
    assert display_request(rfb, expected_hz=hz) == (960, 540, 960, 540)
    # A missing layout leaves the old desktop usable without automatic retries.
    assert read(rfb, 6) == pack(">BBHH", 5, 0, 63, 47)


def exercise(conn, mode, displayed=None):
    rfb = Records(conn)
    commands = {9, 18, 33}
    resizing = mode in ("media_resize", "media_compact")
    if resizing:
        commands.update([16, 31, 32, 34])
    if mode != "media_unsupported":
        commands.update([28, 29])
    assert handshake(conn, "mac", 64, 48, commands=commands, channel=rfb)
    if mode == "media_unsupported":
        assert not rfb.recv(1)
        return
    kind, n = unpack(">HH", read(rfb, 4))
    assert kind == 0x1d00
    config = read(rfb, n)
    assert config[:4] == b"\0\1\0\1" and unpack(">H", config[8:10])[0] == n - 8
    assert config[10:130] == pack(">120s", b"CorgiDesk")
    assert config[130:138] == pack(">II", 1, 4) and len(config) == 192
    w, h, lw, lh, fps, flags = unpack(">IIIIdI", config[164:])
    assert (w, h) in [(1280, 720), (1600, 900), (1920, 1080)]
    assert (w, h, 0) == (lw, lh, flags)
    assert fps >= 60, fps
    if resizing:
        assert fps == (120 if mode == "media_resize" else 60), fps

    def encodings():
        kind, count = unpack(">HH", read(rfb, 4))
        enc = unpack(">" + "i" * count, read(rfb, 4 * count))
        assert kind == 0x200 and enc[0] == 1010 and enc[-1] == 16

    def reply(body):
        rfb.sendall(update(rect(0, 0, 0, 0, 1010, pack(">H", len(body)) + body)))

    encodings()
    assert read(rfb, 16) == pushing(1, 1, 1000000)
    if mode == "media_refused":
        reply(pack(">H6xII", 3, 1, 1))
        assert not rfb.recv(1)
        return
    if mode == "media_timeout":
        conn.settimeout(17)
        # Even if RFB pixels arrive they must never stand in for UDP video.
        rfb.send_record(update(rect(0, 0, 1, 1, 0, bytes(4)), rect(0, 0, 1, 1, 16, pack(">I", 4) + bytes(4))))
        assert not rfb.recv(1)
        return
    with closing(socket.socket(type=socket.SOCK_DGRAM)) as audio, closing(socket.socket(type=socket.SOCK_DGRAM)) as video:
        for sock in [audio, video]:
            sock.bind(("127.0.0.2", 0))
        if mode == "media_compact":
            # Sentinel values do not describe a usable logical desktop.
            rfb.sendall(compact_layout(320, 200, 65535, 65535, True))
            rfb.sendall(compact_layout(64, 48, 64, 48, True))
        else:
            rfb.sendall(layout(64, 48, 1))
        assert read(rfb, 20)[4:6] == b"\x20\x20"
        assert read(rfb, 16) == pushing(1, 1, 1000000)
        reply(pack(">HHIHIHI16x", 1, 1, 0, audio.getsockname()[1], 1, video.getsockname()[1], 1))
        head = read(rfb, 4)
        assert head[:2] == b"\x1c\0"
        offer = head + read(rfb, unpack(">H", head[2:])[0])
        version, flags, a, v, other = unpack(">HIHHH", offer[4:16])
        assert (version, flags, other) == (3, 5, 0)
        offset = 128 + a
        for blob, mode_id in [(offer[128:offset], 8), (offer[offset + 92:], 7)]:
            plist = plistlib.loads(blob)
            assert plist["avcMediaStreamNegotiatorMode"] == mode_id
            assert len(plist["avcMediaStreamOptionCallID"]) == 36
            offer_caps = zlib.decompress(plist["avcMediaStreamNegotiatorMediaBlob"])
            assert b"Viceroy" in offer_caps
        assert b"FLS;MS:-1;" in offer_caps  # H.264 is the baseline.
        hevc_available = b"FLS;LF:-1;" in offer_caps
        assert len(offer) == offset + 92 + v
        reply(pack(">H6xHHH4x", 2, 1, 1, 0) + b"AV")
        encodings()
        audio_peer = receive_report(audio, offer[36:82])
        video_peer = receive_report(video, offer[offset:offset + 46])
        if mode in ("media_no_udp", "media_no_picture"):
            # The encrypted setup has completed and both client reports arrived.
            # Even a single received datagram rules out a completely silent return path.
            if mode == "media_no_picture":
                send_report(video, video_peer, offer[offset:offset + 46], 0)
            conn.settimeout(17)
            assert not rfb.recv(1)
            return
        # A synthetic silent AAC-ELD frame and a replay with the same sequence number.
        if not resizing and mode != "media_retina":
            send(audio, audio_peer, offer[82:128], 101, 1, bytes(8))
            send(audio, audio_peer, offer[82:128], 101, 1, bytes(8))
        if mode == "media_avc":
            for seq in range(2, 6):
                send(audio, audio_peer, offer[82:128], 101, seq, bytes(8), timestamp=48000 + 480 * (seq - 1))
        if mode in ("media_recover", "media_audio_limit"):
            # An authenticated but incomplete AAC-ELD unit closes WebCodecs' decoder.
            # Queue the following good units immediately, before failure is reported.
            bad, good = b"\xff", bytes(8)
            # A successful unit restores the budget of three consecutive retries.
            packets = [bad, good, bad, bad, bad, good, good] if mode == "media_recover" else [bad] * 4 + [good]
            for i, unit in enumerate(packets, 2):
                send(audio, audio_peer, offer[82:128], 101, i, unit, timestamp=48000 + 480 * (i - 1))
        key = offer[offset + 46:offset + 92]
        if mode == "media_bframes":
            reordered_video(video, video_peer, key)
            conn.settimeout(10)
            assert not rfb.recv(1)
            return
        pt = 100 if hevc_available and mode == "media" else 123
        send(video, video_peer, key, pt, 65535, b"no", corrupt=True)
        units = picture(pt == 123)
        # Reverse the FU pair across sequence wrap and repeat both before and after recovery.
        for index in ((0, 2, 2, 1, 2) if mode == "media_avc" else (0, 1, 2)):
            send(video, video_peer, key, pt, 65534 + index, units[index], index == 2)
        if resizing:
            conn.settimeout(9)
            resize_video(rfb, video, video_peer, key, reply, encodings, mode == "media_compact", fps)
            return
        if mode == "media_retina":
            # Synthetic blue 1600x900 IDR. Change the logical dimensions
            # without changing video dimensions or starting another TCP session.
            blue = b64decode(
                "eAAXZ2QQKKy4DIDn8+AiAAADAAIAAAMAeAgABWjuDyyLATlliIQEv/7oyfzLKdCfUQLHl/3r2nHMI9HTDq9Ryj5DaM"
                "ReURDAAAADAAADAAADAAADAAQ1/mdecGr+g7hIAAADAAADAH4AAAMDLAAAIqAAAhYAADUAAAZIAADiAAAfwAAEyAAB"
                "DQAAQEAADFAAA7AAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAA"
                "MAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMA"
                "AAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAAMAAA"
                "MAAAMAAAMAACAh"
            )

            def present(lw, lh):
                nonlocal key
                key = renegotiate(rfb, display_layout(1600, 900, lw, lh), key, reply, encodings)
                send(video, video_peer, key, 123, 1, blue)

            displayed(rfb, present)
            return
        if displayed:
            # Keep the existing peer's outbound tracks active when the UI
            # unmutes or a freshly reopened viewer is still starting audio.
            def silence(index):
                assert index >= 2
                send_report(audio, audio_peer, offer[82:128], index)
                send_report(video, video_peer, key, index)
                send(audio, audio_peer, offer[82:128], 101, index, bytes(8),
                     timestamp=48000 + 480 * (index - 1))

            displayed(rfb, silence)
            return
        # Skip one sequence number and send an orphaned FU tail. Expect a protected PLI.
        send(video, video_peer, key, pt, 65538, picture(pt == 123)[-1], timestamp=48800)

        def expect_pli():
            for _ in range(25):
                if video.recv(1500)[:4] == bytes.fromhex("81ce0002"):
                    return
            raise AssertionError("Missing keyframe request")

        expect_pli()
        # This valid predicted frame should not dismiss recovery after loss.
        delta = bytes.fromhex("419a3b105ffffedaaa16" if pt == 123 else "0201d00978819c8c2360")
        send(video, video_peer, key, pt, 65539, delta, timestamp=49600)
        expect_pli()
        for index, unit in enumerate(picture(pt == 123)):
            send(video, video_peer, key, pt, 65540 + index, unit, index == 2, timestamp=50400)
        # Keep both tracks active during a cold launch and decoder restarts. The
        # audio inactivity error at 12 s must not masquerade as retry exhaustion.
        for index in range(13):
            if select.select([conn], [], [], 5)[0]:
                assert not rfb.recv(1)
                return
            send_report(audio, audio_peer, offer[82:128], index)
            send_report(video, video_peer, key, index)
        raise AssertionError(f"{mode}: client still connected after 65 s")


if __name__ == "__main__":
    if sys.argv[2] == "hevc_444":
        hevc_444(sys.argv[1])
        sys.exit(0)
    with closing(socket.socket()) as server:
        server.bind(("127.0.0.2", 0))
        server.listen(1)
        server.settimeout(8)
        env = os.environ.copy()
        env["LOCALAPPDATA"] = os.path.abspath(os.path.join("test-profiles", sys.argv[2]))
        os.makedirs(env["LOCALAPPDATA"], exist_ok=True)
        if sys.argv[2] == "media_no_runtime":
            env["WEBVIEW2_BROWSER_EXECUTABLE_FOLDER"] = os.path.abspath("runtime-not-installed")
        with subprocess.Popen([sys.argv[1], str(server.getsockname()[1]), sys.argv[2]], env=env) as child:
            try:
                modes = ("media_avc", "media_avc") if sys.argv[2] == "media_reconnect" else (sys.argv[2],)
                for mode in modes:
                    with closing(server.accept()[0]) as client:
                        exercise(client, mode)
                assert child.wait(timeout=10) == 0
            finally:
                if child.poll() is None:
                    child.kill()
