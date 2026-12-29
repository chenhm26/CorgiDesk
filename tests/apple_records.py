"""Independent Apple record peer using system AES and synthetic credentials."""
import sys
if sys.platform == "win32":
    from ctypes import byref, c_ulong, c_void_p, create_string_buffer, windll
else:
    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from hashlib import md5, sha1
from struct import pack, unpack
import time

from loopback import read, rect, update


def aes(key, data, iv=bytes(16), decrypt=False):
    if sys.platform != "win32":
        cipher = Cipher(algorithms.AES(key), modes.CBC(iv))
        operation = cipher.decryptor() if decrypt else cipher.encryptor()
        return operation.update(data) + operation.finalize()
    api = windll.bcrypt
    provider, handle = c_void_p(), c_void_p()
    assert not api.BCryptOpenAlgorithmProvider(byref(provider), "AES", None, 0)
    try:
        assert not api.BCryptGenerateSymmetricKey(provider, byref(handle), None, 0, key, len(key), 0)
        transform = api.BCryptDecrypt if decrypt else api.BCryptEncrypt
        result = create_string_buffer(len(data))
        size = c_ulong()
        assert not transform(handle, data, len(data), None, create_string_buffer(iv), 16,
                             result, len(data), byref(size), 0)
        assert size.value == len(data)
        return result.raw
    finally:
        if handle.value:
            api.BCryptDestroyKey(handle)
        api.BCryptCloseAlgorithmProvider(provider, 0)


class Records:
    def __init__(self, sock, username=b"fixture", password=b"test"):
        self.sock = sock
        self.username = username
        self.password = password
        self.key = bytes(range(16))
        self.iv_in = self.iv_out = bytes(range(16, 32))
        self.rx = self.tx = 0
        self.pending = b""

    def login(self, prime, response):
        # The loopback server's public value is 4 for generator 2.
        public = int.from_bytes(response[128:], "big")
        shared = pow(public, 2, int.from_bytes(prime, "big")).to_bytes(len(prime), "big")
        self.wrap = md5(shared).digest()
        # Account fields use independent 16-byte blocks, including for long test passwords.
        fields = b"".join(aes(self.wrap, response[i:i + 16], decrypt=True) for i in range(0, 128, 16))
        assert fields[:64].split(b"\0", 1)[0] == self.username
        assert fields[64:].split(b"\0", 1)[0] == self.password

    def activate(self):
        assert read(self.sock, 20) == bytes.fromhex("1200000100010001000000011200000200010000")
        material = pack(">I", 1) + aes(self.wrap, self.key) + aes(self.wrap, self.iv_in)
        self.sock.sendall(bytes.fromhex("1400000400010002") + update(rect(0, 0, 0, 0, 1103, material)))

    def recv(self, n):
        while not self.pending:
            first = self.sock.recv(1)
            if not first:
                return b""
            size = unpack(">H", first + read(self.sock, 1))[0]
            block = read(self.sock, size)
            data = aes(self.key, block, self.iv_in, True)
            self.iv_in = block[-16:]
            assert sha1(pack(">I", self.rx) + data[:-20]).digest() == data[-20:]
            self.rx += 1
            self.pending = data[2:2 + unpack(">H", data[:2])[0]]
        result, self.pending = self.pending[:n], self.pending[n:]
        return result

    def record(self, payload, corrupt=False):
        body = pack(">H", len(payload)) + payload + bytes((-len(payload) - 22) % 16)
        digest = sha1(pack(">I", self.tx) + body).digest()
        self.tx += 1
        encrypted = aes(self.key, body + (bytes(20) if corrupt else digest), self.iv_out)
        self.iv_out = encrypted[-16:]
        return pack(">H", len(encrypted)) + encrypted

    def send_record(self, payload, corrupt=False, slow=False):
        wire = self.record(payload, corrupt)
        if slow:
            # A single encrypted record spanning multiple network reads.
            for i in range(0, len(wire), 4000):
                if i:
                    time.sleep(.032)  # approximately 1 Mbps
                self.sock.sendall(wire[i:i + 4000])
        else:
            self.sock.sendall(wire)

    def sendall(self, data):
        # A rectangle header, compressed body or cursor ID can span records.
        stride = 19 if len(data) < 4096 else 32768
        for i in range(0, len(data), stride):
            self.send_record(data[i:i + stride])
