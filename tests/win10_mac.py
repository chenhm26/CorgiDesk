"""One-shot local witness for CorgiDesk tests. Start from the dedicated Mac console."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import plistlib
import re
import secrets
import socket
import stat
import subprocess
import sys
import time


def require(ok, code):
    if not ok:
        raise Stop(code)


class Stop(Exception):
    pass


def run(*args, timeout=6):
    return subprocess.run(args, check=True, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                          stdin=subprocess.DEVNULL, timeout=timeout).stdout


def lock_flag(rows, uid):
    # Absence on a valid logged-in console is NOT proof that no password is required.
    require(len(rows) == 1, "console_count")
    row = rows[0]
    require(row.get("kCGSSessionOnConsoleKey") is True and
            row.get("kCGSSessionUserIDKey") == uid and
            row.get("kCGSessionLoginDoneKey") is True, "console_identity")
    flag = row.get("CGSSessionScreenIsLocked", False)
    require(type(flag) is bool, "lock_unknown")
    return flag


def locked():
    require(os.stat("/dev/console").st_uid == os.getuid(), "console_changed")
    root, = plistlib.loads(run("/usr/sbin/ioreg", "-n", "Root", "-d1", "-a"))
    return lock_flag(root["IOConsoleUsers"], os.getuid())


def screen_peer(table):
    listeners = 0
    peers = []
    for line in table.splitlines():
        fields = line.split()
        if not fields or not fields[0].startswith("tcp"):
            continue
        require(len(fields) >= 6, "tcp_layout")
        local, remote, state = fields[3:6]
        if not local.endswith(".5900"):
            continue
        if state == "LISTEN":
            listeners += 1
        elif state not in {"TIME_WAIT", "CLOSED"}:
            require(state == "ESTABLISHED" and local == "127.0.0.1.5900" and
                    re.fullmatch(r"127\.0\.0\.1\.\d+", remote), "other_screen_session")
            peers.append(remote)
    require(listeners and len(peers) <= 1, "screen_unavailable_or_busy")
    return peers[0] if peers else None


def peer():
    return screen_peer(run("/usr/sbin/netstat", "-an", "-p", "tcp").decode("ascii"))


def document(path, action):
    # Never read the body of a different document. No System Events keystrokes.
    script = '''
    on run argv
        set wanted to item 1 of argv
        set op to item 2 of argv
        tell application "TextEdit"
            if op is "open" then
                if (count documents) is not 0 then error "busy"
                open (POSIX file wanted)
                activate
            end if
            if (count documents) is not 1 then error "count"
            set doc to front document
            if (path of doc as text) is not wanted then error "path"
            if op is "close" then
                close doc saving no
                return "closed"
            end if
            if not frontmost then error "focus"
            return text of doc as text
        end tell
    end run'''
    data = run("/usr/bin/osascript", "-e", script, str(path), action, timeout=15)
    require(data.endswith(b"\n"), "editor_response")
    return data[:-1]  # remove osascript's one newline, never strip the user's result


def board(action, target, revision=""):
    # The only clipboard operation is on the dedicated Mac, with an empty board.
    js = '''
    ObjC.import("AppKit")
    function run(args) {
        const p = $.NSPasteboard.generalPasteboard
        if (args[0] === "empty" || args[0] === "publish") {
            if ((ObjC.deepUnwrap(p.types) || []).length !== 0) return "busy"
            if (args[0] === "empty") return "empty"
            p.clearContents
            if (!p.setStringForType($(args[1]), $.NSPasteboardTypeString)) throw Error("failed")
            return String(p.changeCount)
        }
        if (String(p.changeCount) !== args[2] ||
            ObjC.unwrap(p.stringForType($.NSPasteboardTypeString)) !== args[1]) throw Error("changed")
        p.clearContents
        return "cleared"
    }'''
    return run("/usr/bin/osascript", "-l", "JavaScript", "-e", js,
               action, str(target), revision).decode().strip()


def small_file(path):
    info = path.lstat()
    require(stat.S_ISREG(info.st_mode) and info.st_nlink == 1 and
            0 < info.st_size <= 4096, "unexpected_file")
    with path.open("rb") as f:
        data = f.read(4097)
    require(len(data) == info.st_size, "file_changed")
    return data


def digest(data):
    return hashlib.sha256(data).hexdigest()


class Witness:
    def __init__(self, folder, allow_lock):
        self.origin = None
        self.allow_lock = allow_lock
        self.folder = folder
        self.note = folder / "input.txt"
        self.up = folder / "outbound.txt"
        self.back = folder / "return.txt"
        self.revision = None
        self.opened = False
        self.expected = {}
        self.round = 0

    def idle(self):
        require(peer() is None and not locked(), "not_idle")

    def active(self):
        require(self.origin and peer() == self.origin and not locked(), "session_changed")

    def clear(self):
        if self.revision:
            require(board("clear", self.back, self.revision) == "cleared", "board_changed")
            self.revision = None

    def cleanup(self):
        # Keep cleaning unrelated test files after a failure, but report it.
        clean = True
        try:
            self.clear()
        except Exception:
            clean = False
        if self.opened:
            try:
                if document(self.note, "read") in (b"", "中文骑行".encode()):
                    document(self.note, "close")
                    self.opened = False
            except Exception:
                clean = False
        for path, expected in self.expected.items():
            if path == self.note and self.opened:
                continue
            try:
                if (not path.is_symlink() and path.stat().st_size <= 4096
                        and digest(path.read_bytes()) == expected):
                    path.unlink()
            except FileNotFoundError:
                continue  # Already gone.
            except OSError:
                clean = False
        try:
            self.folder.rmdir()
        except OSError:
            return False
        return clean and not self.opened and self.revision is None

    def step(self, op):
        if op == "ready":
            self.idle()
            return {}
        if op == "connected":
            require(self.origin is None and self.round < 2, "bad_round")
            self.origin = peer()
            self.active()
            self.round += 1
            return {}
        if op == "gone":
            require(self.origin is not None, "no_session")
            for _ in range(24):
                conn = peer()
                if conn is None:
                    self.origin = None
                    return {"lock_flag": locked()}
                require(conn == self.origin, "session_changed")
                time.sleep(.25)
            raise Stop("disconnect_timeout")
        if op == "post":
            require(self.origin is None and peer() is None, "unexpected_peer")
            return {"lock_flag": locked()}
        if op == "locked":
            require(self.allow_lock and self.round == 2, "lock_not_armed")
            require(self.origin and peer() == self.origin, "session_changed")
            return {"lock_flag": locked()}
        self.active()
        if op == "before_lock":
            require(self.allow_lock and self.round == 2 and not self.opened and
                    self.revision is None and len(self.expected) == 3, "lock_not_armed")
        elif op == "open":
            self.note.touch(mode=0o600, exist_ok=False)
            self.expected[self.note] = digest(b"")
            self.opened = True
            require(document(self.note, "open") == b"", "editor_not_blank")
        elif op == "focus":
            require(self.opened and document(self.note, "read") == b"", "editor_not_blank")
        elif op == "input":
            raw = document(self.note, "read")
            return {"bytes": len(raw), "sha256": digest(raw)}
        elif op == "close":
            require(document(self.note, "read") == "中文骑行".encode(), "input_changed")
            document(self.note, "close")
            self.opened = False
        elif op == "upload":
            if not self.up.exists():
                return {"waiting": True}
            data = small_file(self.up)
            self.expected[self.up] = digest(data)
            return {"bytes": len(data), "sha256": digest(data)}
        elif op == "return":
            data = small_file(self.up)
            require(digest(data) == self.expected[self.up], "upload_changed")
            data += b"\nMac return " + secrets.token_hex(16).encode()
            with self.back.open("xb") as out:
                out.write(data)
            self.expected[self.back] = digest(data)
            revision = board("publish", self.back)
            require(revision.isdecimal(), "pasteboard")
            self.revision = revision
            return {"bytes": len(data), "sha256": digest(data)}
        elif op == "clear":
            self.clear()
        elif op != "guard":
            raise Stop("unknown_step")
        return {}


def emit(conn, **fields):
    conn.sendall((json.dumps(fields) + "\n").encode("ascii"))


def serve(conn, witness, code):
    conn.settimeout(180)
    import pwd
    try:
        emit(conn, version=1, mac=platform.mac_ver()[0], lock=witness.allow_lock,
             account=pwd.getpwuid(os.getuid()).pw_name, folder=witness.folder.name)
        with conn.makefile("rb") as stream:
            require(stream.readline(64) == (code + "\n").encode(), "pairing")
            emit(conn, ok=True)
            while True:
                line = stream.readline(64)
                if not line or line == b"finish\n":
                    break
                require(line.endswith(b"\n"), "bad_operation")
                emit(conn, ok=True, **witness.step(line[:-1].decode("ascii")))
    except Stop as exc:
        emit(conn, error=str(exc))
    except Exception:
        emit(conn, error="mac_probe_failed")
    finally:
        ok = witness.cleanup()
        print("Scratch cleanup:", "OK" if ok else "CHECK MANUALLY", flush=True)
        try:
            emit(conn, ok=True, cleaned=ok)
        except OSError:
            print("Cannot confirm cleanup to Windows. Check both hosts.", file=sys.stderr)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--allow-lock", action="store_true")
    args = parser.parse_args()
    require(sys.platform == "darwin" and not os.getenv("SSH_CONNECTION") and
            os.getuid() != 0 and sys.stdin.isatty(), "use_local_mac_console")
    require(not locked() and peer() is None, "mac_busy")
    require(board("empty", "-") == "empty", "mac_pasteboard_not_empty")
    import pwd
    require(str(Path.home()) == "/Users/" + pwd.getpwuid(os.getuid()).pw_name, "use_standard_home")
    phrase = "DEDICATED LOCK" if args.allow_lock else "DEDICATED"
    require(input("Exclusive test Mac, on-site recovery available. Type " + phrase + ": ") == phrase,
            "not_confirmed")
    os.umask(0o077)
    root = Path.home()
    control = root / ".corgidesk-win10"
    control.mkdir(mode=0o700)
    address = control / "witness.sock"
    try:
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as listener:
            listener.bind(str(address))
            listener.listen(1)
            listener.settimeout(300)
            code = secrets.token_hex(4)
            print("Pair within 5 minutes:", code, flush=True)
            conn, _ = listener.accept()
            with conn:
                folder = root / ("CorgiTest-" + secrets.token_hex(12))
                folder.mkdir(mode=0o700)
                print("Scratch:", folder.name, flush=True)
                serve(conn, Witness(folder, args.allow_lock), code)
    finally:
        address.unlink(missing_ok=True)
        control.rmdir()


if __name__ == "__main__":
    try:
        main()
    except (Exception, KeyboardInterrupt) as exc:
        sys.exit(str(exc) if isinstance(exc, Stop) else "Witness stopped. Check the Mac locally.")
