"""Exercise the hash-checked beta.33 viewer against a synthetic peer on this PC only.

No real Mac, SSH, system keystrokes, file chooser or OS clipboard. All window
messages go to a temporary copy of the pinned EXE on a private Windows desktop.
"""
from concurrent.futures import ThreadPoolExecutor
from contextlib import closing, contextmanager
import ctypes as c
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
from unittest.mock import patch

from apple_peer import message
from loopback import listener, rect, secure_desktop, update
import win10_public as win


@contextmanager
def fixture_input(round_no):
    # The fixture has no credential provider or live mode.
    buf = c.create_unicode_buffer("test")
    yield buf, 4


class LocalPeer:
    account = "desktop"

    def __init__(self, server):
        address, self.port = server.getsockname()
        win.require(address == "127.0.0.1", "not_loopback")
        self.target = f"{address}:{self.port}"
        self.events = []

    def ownership(self, pid=None):
        win.owns(list(win.sockets()), self.port, os.getpid(), pid)

    def serve(self, server, pixel):
        with closing(server.accept()[0]) as sock:
            peer = secure_desktop(sock, "mac", 640, 360)
            sock.settimeout(20)
            peer.sendall(update(rect(0, 0, 640, 360, 0, pixel * (640 * 360))))
            try:
                while True:
                    self.events.append(message(peer))
            except EOFError:
                return

    def call(self, op):
        if op == "input":
            expected = [("key", down, ord(ch) | 0x1000000)
                        for ch in win.SAMPLE for down in (1, 0)]
            if len(self.events) < len(expected):
                return {}
            win.require(self.events == expected, "unexpected_ime")
            received = "".join(chr(symbol & 0xffffff) for _, down, symbol in self.events if down).encode()
            return {"bytes": len(received), "sha256": win.digest(received)}
        if op == "gone":
            return {"lock_flag": False}  # Fixture stays online. Never infer a Mac lock.
        win.require(op in {"ready", "connected", "open", "focus", "close", "before_lock"}, "unexpected_op")
        return {}


def session(viewer, server, pool, number):
    peer = viewer.mac
    peer.events.clear()
    color = bytes((48, 32, 16, 0)) if number == 1 else bytes((16, 32, 112, 0))
    worker = pool.submit(peer.serve, server, color)
    try:
        with patch.object(win, "password", fixture_input):
            duration, dialog = viewer.connect(number)
        stats = viewer.frame(duration, dialog)
        win.require((stats["width"], stats["height"]) == (640, 360), "dimensions")
        ui, hwnd = viewer.ui, viewer.win
        width, height = ui.size(hwnd)
        win.until(lambda: ui.snapshot(hwnd, None)(width // 2, height // 2) == color[:3],
                  reason="wrong_rendered_pixel")
        if number == 1:
            evidence = viewer.ime()
            win.require(evidence["exact_once"], "ime")
            expected = [("key", down, ord(ch) | 0x1000000) for ch in win.SAMPLE for down in (1, 0)]
        else:
            # Only the test peer sees these viewer messages. No OS lock is invoked.
            viewer.request_lock()
            keys = (0xffe4, 0xffeb, ord("q"))
            expected = ([("key", 1, key) for key in keys] +
                        [("key", 0, key) for key in reversed(keys)])
        win.until(lambda: len(peer.events) >= len(expected), reason="missing_events")
        viewer.disconnect()
        worker.result(timeout=5)
        win.require(peer.events == expected, "duplicate_or_missing_events")
        return dict(stats, center_bgr=color[:3].hex(), key_events=len(peer.events), password_empty=True)
    except Exception:
        if worker.done():
            worker.result()
        raise


def run(exe):
    win.require(__debug__ and sys.platform == "win32" and c.sizeof(c.c_void_p) == 8, "requires_windows_x64")
    win.require(exe.is_file() and exe.name == "CorgiDesk.exe" and win.file_sha(exe) == win.SHA, "wrong_exe")
    with tempfile.TemporaryDirectory(prefix="cd33-local-") as temp, closing(listener()) as server:
        root = Path(temp).resolve()
        win.require(root.drive and not root.drive.startswith("\\\\"), "local_directory")
        copy = root / "CorgiDesk.exe"
        shutil.copyfile(exe, copy)
        win.require(win.file_sha(copy) == win.SHA, "copy_changed")
        peer = LocalPeer(server)
        with patch.dict(os.environ, CORGIDESK_ISOLATED_UI="1"), ThreadPoolExecutor(1) as pool:
            viewer = win.Viewer(copy, root, peer)
            try:
                viewer.start()
                proc, hwnd = viewer.proc, viewer.win
                rounds = [session(viewer, server, pool, n) for n in (1, 2)]
                win.require(viewer.proc is proc and viewer.win == hwnd and viewer.home(), "changed_window")
            finally:
                closed = viewer.finish()
            win.require(closed, "viewer_cleanup")
    win.require(not root.exists(), "profile_cleanup")
    return dict(result="PASS", mode="synthetic_loopback", exe_sha256=win.SHA, rounds=rounds,
                profile_removed=True, same_process=True, ime_wire="PASS", lock_chord="PASS",
                mac_lock="SKIP", mac_document="SKIP", mac_transfer="SKIP")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("Usage: python tests/beta33_loopback.py path/to/CorgiDesk.exe")
    print(json.dumps(run(Path(sys.argv[1]))))
