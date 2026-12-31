"""Public beta.33 Win10 hardware regression. Without --live only inspect the file."""
import argparse
import contextlib
import ctypes as c
from ctypes import wintypes as w
import datetime
import hashlib
import json
import os
from pathlib import Path
import queue
import re
import secrets
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time

VERSION = "0.14.0-beta.33"
SHA = "331bcbb4a14ceca749d9cfd8fef4df065c7c615daee5f75e4173d88e2ac0a7ac"
STEPS = ("artifact", "isolation", "login", "first_frame", "ime", "upload", "download",
         "disconnect", "relogin", "reconnect_frame", "lock_request", "lock_observed",
         "final_disconnect", "lock_after_disconnect", "cleanup")
LOCK = {"lock_request", "lock_observed", "lock_after_disconnect"}
SAMPLE = "中文骑行"


class Block(Exception):
    pass


def require(test, reason):
    if not test:
        raise Block(reason)


def stamp():
    return datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def file_sha(path):
    h = hashlib.sha256()
    with path.open("rb") as src:
        for chunk in iter(lambda: src.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def until(check, seconds=12, reason="timeout", interval=.06):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        value = check()
        if value:
            return value
        time.sleep(interval)
    raise Block(reason)


def diagnostics(heading, text):
    lines = text.splitlines()
    require(heading.startswith(("桌面已加密。", "Desktop encrypted.")), "no_encrypted_session")
    require(len(lines) > 2 and lines[0].startswith("CorgiDesk " + VERSION + " ") and
            lines[1].startswith(("共享原屏 · ", "Share Mac screen · ")) and
            lines[1].endswith("    OK"), "wrong_session")
    pixels = re.search(r"(?:桌面时长|Desktop time)\s+\d+ s +([1-9]\d*) × ([1-9]\d*)", text)
    counters = re.search(r"(?:提交画面|Published) +([1-9]\d*) +Windows (?:已绘制|drawn) +([1-9]\d*)", text)
    if not (pixels and counters):
        return None
    return dict(width=int(pixels[1]), height=int(pixels[2]),
                published=int(counters[1]), drawn=int(counters[2]))


def check_hash(result, data):
    require(result.get("bytes") == len(data) and result.get("sha256") == digest(data),
            "content_mismatch")
    return {"bytes": len(data), "sha256": digest(data)}


def check_platform(version, bits):
    require(version.major == 10 and version.minor == 0 and 10240 <= version.build < 22000
            and version.product_type == 1 and bits == 64, "requires_win10_x64")


def sockets():
    table = c.WinDLL("iphlpapi").GetExtendedTcpTable
    length = w.DWORD()
    for _ in range(4):
        buf = c.create_string_buffer(length.value) if length.value else None
        rc = table(buf, c.byref(length), False, socket.AF_INET, 5, 0)
        if rc == 122:
            continue
        require(rc == 0 and buf, "tcp_inspection")
        count, = struct.unpack_from("<I", buf)
        for i in range(count):
            state, local, lp, remote, rp, pid = struct.unpack_from("<I4sI4sII", buf, 4 + i * 24)
            yield (state, socket.inet_ntoa(local), socket.ntohs(lp),
                   socket.inet_ntoa(remote), socket.ntohs(rp), pid)
        return
    raise Block("tcp_unstable")


def owns(rows, port, ssh_pid, viewer_pid=None):
    listeners = [(ip, pid) for state, ip, lp, _, _, pid in rows if state == 2 and lp == port]
    require(listeners == [("127.0.0.1", ssh_pid)], "tunnel_not_owned")
    linked = [(ip, lp, remote, pid) for state, ip, lp, remote, rp, pid in rows
              if state == 5 and remote == "127.0.0.1" and rp == port]
    if viewer_pid is None:
        require(not linked, "unexpected_client")
    else:
        require(len(linked) == 1 and linked[0][0] == "127.0.0.1" and linked[0][3] == viewer_pid
                and any(state == 5 and lp == port and rp == linked[0][1] and pid == ssh_pid
                        for state, _, lp, _, rp, pid in rows), "wrong_viewer_connection")


def validate_config(content):
    keys = set()
    for raw in content.splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        fields = line.split(None, 1)
        key = fields[0].lower()
        require(len(fields) == 2 and key not in keys and
                key in {"host", "hostname", "port", "user", "identityfile", "identitiesonly"},
                "invalid_lab_ssh_config")
        if not keys:
            require(key == "host" and fields[1] == "corgidesk-win10", "invalid_lab_ssh_config")
        keys.add(key)
    require({"host", "hostname", "user"} <= keys, "invalid_lab_ssh_config")


class Witness:
    """Windows OpenSSH, dedicated config, known host only, no SSH password fallback."""
    def __init__(self):
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            self.port = s.getsockname()[1]
        self.target = "127.0.0.1:" + str(self.port)
        config = Path.home() / ".ssh" / "corgidesk_win10"
        require(config.is_file(), "missing_lab_ssh_config")
        # This separate SSH profile cannot inherit forwards, shell commands or a control socket.
        validate_config(config.read_text(encoding="utf-8"))
        ssh = Path(os.environ["SystemRoot"]) / "System32" / "OpenSSH" / "ssh.exe"
        cmd = [str(ssh), "-F", str(config), "-T", "-a", "-x",
               "-oBatchMode=yes", "-oPreferredAuthentications=publickey",
               "-oStrictHostKeyChecking=yes", "-oUpdateHostKeys=no",
               "-oConnectTimeout=8", "-oExitOnForwardFailure=yes", "-oServerAliveInterval=10",
               "-oServerAliveCountMax=2", "-L", self.target + ":127.0.0.1:5900",
               "corgidesk-win10", "exec /usr/bin/nc -U .corgidesk-win10/witness.sock"]
        self.proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
        self.q = queue.Queue(maxsize=16)
        self.paired = False
        self.closed = False
        threading.Thread(target=self.reader, daemon=True).start()

    def reader(self):
        while True:
            line = self.proc.stdout.readline(1024)
            self.q.put(line)
            if not line or not line.endswith(b"\n"):
                break

    def read(self):
        try:
            reply = json.loads(self.q.get(timeout=24))
        except (queue.Empty, ValueError):
            raise Block("witness_unavailable") from None
        require(type(reply) is dict, "witness_protocol")
        # Never log raw replies, stderr, exception messages, account or path.
        if "error" in reply:
            self.closed = True
            allowed = {"other_screen_session", "screen_unavailable_or_busy", "console_count",
                       "not_idle", "session_changed", "editor_not_blank", "lock_not_armed",
                       "pairing", "console_identity", "console_changed", "lock_unknown",
                       "board_changed", "disconnect_timeout", "mac_probe_failed", "pasteboard"}
            raise Block(reply["error"] if reply["error"] in allowed else "witness_rejected")
        return reply

    def call(self, op):
        require(not self.closed and self.proc.poll() is None, "witness_stopped")
        self.proc.stdin.write((op + "\n").encode("ascii"))
        self.proc.stdin.flush()
        reply = self.read()
        require(reply.get("ok") is True, "witness_operation")
        return reply

    def pair(self, want_lock):
        hello = self.read()
        require(hello.get("version") == 1 and hello.get("lock") is want_lock, "lock_mode_mismatch")
        self.account = hello["account"]
        self.folder = hello["folder"]
        require(re.fullmatch("[A-Za-z0-9_.-]{1,32}", self.account) and
                re.fullmatch("CorgiTest-[a-f0-9]{24}", self.folder) and
                re.fullmatch(r"\d+(?:\.\d+){1,2}", hello["mac"]), "witness_identity")
        self.ownership()
        import getpass
        import warnings
        with warnings.catch_warnings():
            warnings.simplefilter("error", getpass.GetPassWarning)
            code = getpass.getpass("Mac pairing code: ")
        require(re.fullmatch("[0-9a-f]{8}", code), "pairing")
        self.call(code)
        self.paired = True
        self.call("ready")
        return hello["mac"]

    def ownership(self, pid=None):
        require(self.proc.poll() is None, "ssh_exited")
        owns(list(sockets()), self.port, self.proc.pid, pid)

    def finish(self):
        cleaned = False
        try:
            if self.closed:
                cleaned = self.read().get("cleaned") is True
            elif self.paired:
                cleaned = self.call("finish").get("cleaned") is True
        finally:
            try:
                self.proc.stdin.close()
            except OSError:
                cleaned = False
            try:
                result = self.proc.wait(3)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                result = self.proc.wait(3)
                cleaned = False
        return cleaned and result == 0


@contextlib.contextmanager
def password(round_no):
    # Avoid Python str copies of the password. No redirected input or fallback to echo.
    k = c.WinDLL("kernel32", use_last_error=True)
    k.GetStdHandle.restype = w.HANDLE
    h = w.HANDLE(k.GetStdHandle(-10))
    mode, count = w.DWORD(), w.DWORD()
    buf = c.create_unicode_buffer(256)
    require(k.GetConsoleMode(h, c.byref(mode)), "interactive_console_only")
    print("Mac login password (%s/2, hidden): " % round_no, end="", file=sys.stderr, flush=True)
    require(k.SetConsoleMode(h, (mode.value | 3) & ~4), "console_mode")
    try:
        try:
            require(k.ReadConsoleW(h, buf, len(buf) - 1, c.byref(count), None), "console_read")
        finally:
            restored = k.SetConsoleMode(h, mode.value)
            print(file=sys.stderr)
            require(restored, "console_restore")
        n = count.value
        require(n >= 3 and buf[n-2:n] == "\r\n", "invalid_length")
        n -= 2
        buf[n] = "\0"
        length = k.WideCharToMultiByte(65001, 0x80, buf, n, None, 0, None, None)
        require(0 < length <= 63 and all(buf[i] != "\0" for i in range(n)), "invalid_length")
        yield buf, n
    finally:
        c.memset(c.addressof(buf), 0, c.sizeof(buf))


def scoped_send(hwnd, msg, wp, lp):
    result = c.c_size_t()
    require(send_timeout(hwnd, msg, wp, lp, 0x22, 4000, c.byref(result)), "viewer_not_responding")
    return result.value


class Viewer:
    def __init__(self, exe, root, mac):
        global send_timeout
        os.environ["CORGIDESK_ISOLATED_UI"] = "1"
        import ui_smoke as ui
        import ui_viewer
        self.ui, self.u, self.mac = ui, ui.user, mac
        send_timeout = self.u.SendMessageTimeoutW
        send_timeout.argtypes = (w.HWND, w.UINT, w.WPARAM, w.LPARAM, w.UINT, w.UINT, c.POINTER(c.c_size_t))
        send_timeout.restype = w.LPARAM
        ui.send = scoped_send
        env = ui.quiet_environment(str(root))
        env = {k: v for k, v in env.items() if k.upper() in {
            "SYSTEMROOT", "WINDIR", "LOCALAPPDATA", "USERPROFILE", "SYSTEMDRIVE",
            "PROCESSOR_ARCHITECTURE", "PROGRAMDATA", "PROGRAMFILES", "COMMONPROGRAMFILES"}}
        env.update(USERPROFILE=str(root), APPDATA=str(root), TEMP=str(root), TMP=str(root),
                   PATH=str(Path(os.environ["SystemRoot"]) / "System32"))
        ui_viewer.desktop_name += "-" + secrets.token_hex(8)
        self.root = root
        self.win = None
        self.proc = ui_viewer.launch_viewer(exe, env, activate=True)

    def own(self, hwnd):
        pid = w.DWORD()
        require(hwnd and self.proc.poll() is None and
                self.u.GetWindowThreadProcessId(hwnd, c.byref(pid)) and
                pid.value == self.proc.pid, "window_ownership")
        return hwnd

    def field(self, number, dialog=None):
        return self.own(self.u.GetDlgItem(self.own(dialog or self.win), number))

    def home(self):
        self.own(self.win)
        return all(self.u.IsWindowVisible(self.field(i)) and self.u.IsWindowEnabled(self.field(i))
                   for i in (101, 102, 103))

    def start(self):
        import ui_viewer
        require(isinstance(self.proc, ui_viewer.PrivateViewer) and ui_viewer.desktop, "not_isolated")
        self.win = until(lambda: self.ui.find_viewer(self.proc.pid) if self.proc.poll() is None else None)
        until(self.home)
        self.ui.login_options(self.win)
        self.own(self.win)

    def button(self, dlg, labels=None):
        button = self.field(1, dlg)
        until(lambda: self.u.IsWindowEnabled(button))
        if labels:
            require(self.ui.value_of(button) in labels, "unexpected_confirmation")
        require(self.u.PostMessageW(self.own(button), 0xf5, 0, 0), "button")
        until(lambda: not self.u.IsWindow(dlg))

    def guard(self, op="guard"):
        self.own(self.win)
        self.mac.ownership(self.proc.pid)
        return self.mac.call(op)

    def connect(self, number):
        ui, mac = self.ui, self.mac
        until(self.home)
        ui.login_options(self.win)
        target, account, secret = [self.field(i) for i in (101, 102, 103)]
        require(not ui.send(secret, 0xe, 0, 0), "password_not_blank")
        ui.fill(target, mac.target)
        ui.fill(account, mac.account)
        ui.paint_controls(self.win)
        ui.home_click(self.win, "standard")
        require(ui.send(secret, 0xd2, 0, 0), "unmasked_password")  # EM_GETPASSWORDCHAR
        with password(number) as (buf, length):
            mac.call("ready")
            mac.ownership()
            require(self.home() and ui.value_of(target) == mac.target and
                    ui.value_of(account) == mac.account and self.field(103) == secret and
                    ui.send(secret, 0xd2, 0, 0), "form_changed")
            require(ui.send(secret, 0xc, 0, c.addressof(buf)) and
                    ui.send(secret, 0xe, 0, 0) == length, "password_entry")
            start = time.perf_counter()
            require(self.u.PostMessageW(self.own(self.win), 0x111, 1, 0), "submit")
        # Never click through an unknown prompt or retry a rejected credential.
        until(lambda: not self.u.IsWindowVisible(self.field(101)), 30, "no_desktop_or_login_denied", interval=.01)
        elapsed = round((time.perf_counter() - start) * 1000, 2)
        ui.wait_for_desktop(self.own(self.win))
        self.guard("connected")
        ui.post_button(self.win, "details")
        dlg = self.own(ui.owned_dialog(self.win, 701))
        diagnostics(ui.value_of(self.field(401, dlg)), ui.value_of(self.field(402, dlg)))
        return elapsed, dlg

    def frame(self, elapsed, dlg):
        ui = self.ui
        def read():
            return diagnostics(ui.value_of(self.field(401, dlg)), ui.value_of(self.field(402, dlg)))
        stats = until(read, reason="no_drawn_frame")
        self.button(dlg)
        ui.wait_for_keyboard(self.win)
        return dict(submit_to_view_ms=elapsed, **stats)

    def ime(self):
        ui = self.ui
        self.guard("open")
        require(ui.menu_items(self.win, "ime", select=8) in ("Windows 输入法", "Windows IME"), "ime_mode")
        ui.wait_for_keyboard(self.win)
        self.guard("focus")
        ui.wait_for_keyboard(self.win)
        # tests/ime_ui.py, WM_IME_STARTCOMPOSITION / UNICODE CHAR / END.
        ui.send(self.own(self.win), 0x10d, 0, 0)
        for unit, in struct.iter_unpack("<H", SAMPLE.encode("utf-16le")):
            ui.send(self.own(self.win), 0x286, unit, 1)
        ui.send(self.own(self.win), 0x10e, 0, 0)
        raw = SAMPLE.encode()
        until(lambda: self.guard("input").get("sha256") == digest(raw), reason="ime_not_exact")
        time.sleep(.8)
        evidence = check_hash(self.guard("input"), raw)
        self.guard("close")
        return dict(method="WM_IME_CHAR", exact_once=True, **evidence)

    def picker(self, path, titles):
        ui, u = self.ui, self.u
        def find():
            d = None
            while True:
                d = u.FindWindowExW(None, d, "#32770", None)
                if not d:
                    return None
                if u.GetWindow(d, 4) == self.win and u.IsWindowVisible(d):
                    self.own(d)
                    if ui.value_of(d) in titles:
                        return d
        dlg = until(find, reason="picker_title")
        def filename():
            edits = []
            @c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
            def collect(h, _):
                name = c.create_unicode_buffer(64)
                u.GetClassNameW(h, name, len(name))
                if name.value == "Edit" and u.IsWindowVisible(h) and u.IsWindowEnabled(h):
                    parent = h
                    while parent and parent != dlg:
                        if u.GetDlgCtrlID(parent) in (0x480, 0x47c, 1001):  # edt1, cmb13, file name
                            edits.append(h)
                            break
                        parent = u.GetAncestor(parent, 1)
                return True
            u.EnumChildWindows(dlg, collect, 0)
            return edits[0] if len(edits) == 1 else None
        edit = self.own(until(filename, reason="picker_filename_control"))
        ui.fill(edit, str(path))
        require(ui.value_of(edit) == str(path), "picker_value")
        self.button(dlg)

    def upload(self):
        ui = self.ui
        self.guard()
        panel = self.own(ui.open_settings(self.win))
        share = self.field(211, panel)
        require(self.u.IsWindowEnabled(share) and not ui.send(share, 0xf0, 0, 0), "sharing_not_off")
        ui.send(share, 0xf5, 0, 0)
        require(ui.send(share, 0xf0, 0, 0) == 1, "sharing_not_selected")
        self.button(panel)
        ui.wait_for_keyboard(self.win)
        until(lambda: self.u.GetWindowLongW(self.win, -20) & 0x10)
        path = self.root / "outbound.txt"
        data = ("CorgiDesk 回归 " + secrets.token_hex(64)).encode()
        with path.open("xb") as out:
            out.write(data)
        ui.menu_items(self.win, "transfer", select=63)
        self.picker(path, ("选择要发送的文件", "Choose files to send"))
        dlg = self.own(ui.owned_dialog(self.win, 403))
        dest = "~/" + self.mac.folder
        ui.fill(self.field(403, dlg), dest)
        require(ui.value_of(self.field(402, dlg)).splitlines() == [str(path)] and
                ui.value_of(self.field(403, dlg)) == dest, "upload_manifest")
        self.guard()
        self.button(dlg, ("发送", "Send"))
        def received():
            reply = self.guard("upload")
            return None if reply.get("waiting") else reply
        checked = check_hash(until(received, 25, "upload_missing"), data)
        self.sent = data
        return checked

    def download(self):
        ui = self.ui
        ui.wait_for_keyboard(self.win)
        remote = "/Users/" + self.mac.account + "/" + self.mac.folder + "/return.txt"
        path = self.root / "return.txt"
        require(not path.exists(), "local_collision")
        result = self.guard("return")
        ui.menu_items(self.win, "transfer", select=62)
        self.picker(path, ("另存为新文件或文件夹   " + remote, "Save as a new file or folder   " + remote))
        dlg = self.own(ui.owned_dialog(self.win, 402))
        require(ui.value_of(self.field(402, dlg)).splitlines() == [remote, "  → " + str(path)],
                "download_manifest")
        self.guard()
        self.button(dlg, ("接收", "Receive"))
        until(path.is_file, 25, "download_missing")
        require(not path.is_symlink() and path.stat().st_size <= 4096, "download_type")
        data = path.read_bytes()
        require(data.startswith(self.sent + b"\nMac return ") and data != self.sent, "stale_download")
        checked = check_hash(result, data)
        self.guard("clear")
        return checked

    def disconnect(self):
        self.own(self.win)
        self.mac.ownership(self.proc.pid)
        self.ui.wait_for_keyboard(self.win)
        self.ui.menu_items(self.win, "leave", select=1)
        until(self.home)
        require(not self.ui.send(self.field(103), 0xe, 0, 0), "password_retained")
        self.mac.ownership()
        flag = self.mac.call("gone")["lock_flag"]
        require(type(flag) is bool, "unknown_lock_flag")
        return flag

    def request_lock(self):
        ui = self.ui
        ui.wait_for_keyboard(self.win)
        self.guard("before_lock")
        ui.menu_items(self.win, "remote", select=82)
        dlg = self.own(ui.owned_dialog(self.win, 402))
        identity = ui.value_of(self.field(402, dlg)).splitlines()
        require(len(identity) >= 3 and identity[0] == self.mac.target and
                identity[1] in (self.mac.account + " · 共享原屏", self.mac.account + " · Share Mac screen")
                and "Control + Command + Q" in ui.value_of(self.field(405, dlg)), "lock_target")
        self.guard("before_lock")
        self.button(dlg, ("请求锁屏", "Request lock"))

    def finish(self):
        forced = False
        if self.proc.poll() is None:
            try:
                if self.win and self.u.IsWindow(self.win):
                    self.u.PostMessageW(self.own(self.win), 0x10, 0, 0)
            except Exception:
                forced = True
            try:
                self.proc.wait(4)
            except TimeoutError:
                forced = True
                self.proc.kill()  # original private process handle only
                self.proc.wait(4)
        return not forced and self.proc.poll() == 0


class Report:
    def __init__(self, live, lock):
        self.steps = {k: dict(status="SKIP", reason="not_run") for k in STEPS}
        self.data = dict(schema=1, run_id=secrets.token_hex(8), started_utc=stamp(),
                         mode="hardware" if live else "offline", version=VERSION,
                         expected_sha256=SHA, lock_opt_in=lock, steps=self.steps,
                         physical_unlock_authentication="NOT_TESTED")
        self.lock = lock
        self.live = live
        if not lock:
            for k in LOCK:
                self.steps[k]["reason"] = "lock_not_enabled"

    @contextlib.contextmanager
    def step(self, k):
        begin = time.monotonic()
        entry = self.steps[k] = dict(status="FAIL")
        try:
            yield entry
            entry["status"] = "PASS"
        except Block as exc:
            entry["reason"] = str(exc)
            raise
        except BaseException as exc:
            entry["reason"] = "cancelled" if isinstance(exc, KeyboardInterrupt) else type(exc).__name__
            raise
        finally:
            entry["duration_ms"] = round((time.monotonic() - begin) * 1000, 2)

    def complete(self):
        statuses = [r["status"] for r in self.steps.values()]
        if "FAIL" in statuses:
            status, code = "FAIL", 1
        elif not self.live:
            status, code = "OFFLINE_ONLY", 0
        elif all(s == "PASS" for s in statuses):
            status, code = "PASS", 0
        else:
            status, code = "INCOMPLETE", 2
        self.data.update(result=status, finished_utc=stamp())
        return code


def exercise(report, viewer, mac):
    for i, (login, frame) in enumerate((("login", "first_frame"), ("relogin", "reconnect_frame")), 1):
        with report.step(login) as row:
            timing, dlg = viewer.connect(i)
            row.update(encrypted=True, round=i, original_viewer=True)
        with report.step(frame) as row:
            row.update(viewer.frame(timing, dlg))
        if i == 1:
            for name in ("ime", "upload", "download"):
                with report.step(name) as row:
                    row.update(getattr(viewer, name)())
            with report.step("disconnect") as row:
                row["lock_flag"] = viewer.disconnect()
                row["password_empty"] = True
                time.sleep(1)
                row["delayed_lock_flag"] = mac.call("post")["lock_flag"]
    if report.lock:
        with report.step("lock_request") as row:
            viewer.request_lock()
            row.update(confirmed_in_viewer=True, before_flag=False)
        with report.step("lock_observed") as row:
            until(lambda: viewer.guard("locked")["lock_flag"] is True, 15, "lock_not_seen")
            row["lock_flag"] = True
    with report.step("final_disconnect") as row:
        row["lock_flag"] = viewer.disconnect()
        row["password_empty"] = True
    if report.lock:
        with report.step("lock_after_disconnect") as row:
            samples = row["samples"] = [report.steps["final_disconnect"]["lock_flag"]]
            for _ in range(3):
                time.sleep(1)
                samples.append(mac.call("post")["lock_flag"])
            require(all(s is True for s in samples), "lock_not_retained")


def run(args, report):
    with report.step("artifact") as row:
        require(args.exe is not None and args.exe.is_file() and args.exe.name == "CorgiDesk.exe",
                "supply_public_CorgiDesk_exe")
        actual = row["sha256"] = file_sha(args.exe)
        require(actual == SHA, "unexpected_exe_sha256")
        require(not args.lock or args.live, "lock_requires_live")
    if not args.live:
        return
    mac = viewer = temp = None
    try:
        with report.step("isolation") as row:
            require(args.dedicated and __debug__, "dedicated_and_assertions_required")
            require(sys.platform == "win32", "requires_windows")
            check_platform(sys.getwindowsversion(), c.sizeof(c.c_void_p) * 8)
            require(sys.stdin is sys.__stdin__ and sys.stdin.isatty() and sys.stderr.isatty(),
                    "interactive_terminal_only")
            system = (w.WORD * 64)()
            c.WinDLL("kernel32").GetNativeSystemInfo(c.byref(system))
            require(system[0] == 9, "requires_amd64")
            require(not c.WinDLL("user32").GetSystemMetrics(0x1000), "no_rdp_desktop")
            temp = tempfile.TemporaryDirectory(prefix="CDWin10-")
            root = Path(temp.name).resolve()
            require(root.drive and not root.drive.startswith("\\\\") and len(str(root)) < 170,
                    "local_scratch_only")
            # Launch only a second, freshly verified copy in the test profile.
            exe = root / "CorgiDesk.exe"
            shutil.copyfile(args.exe, exe)
            require(file_sha(exe) == SHA, "copy_changed")
            mac = Witness()
            os_version = mac.pair(args.lock)
            viewer = Viewer(exe, root, mac)
            viewer.start()
            row.update(win10_build=sys.getwindowsversion().build, macos=os_version,
                       profile="temporary", desktop="private", route="ssh_loopback_5900")
        exercise(report, viewer, mac)
    finally:
        if temp or mac or viewer:
            with report.step("cleanup") as row:
                for name, item in (("viewer", viewer), ("mac", mac), ("local", temp)):
                    if item is not None:
                        try:
                            if name == "local":
                                item.cleanup()
                                row[name] = True
                            else:
                                row[name] = item.finish()
                        except Exception:
                            row[name] = False
                require(all(row.get(name, True) for name in ("viewer", "mac", "local")),
                        "check_test_host")


class Parser(argparse.ArgumentParser):
    def error(self, message):
        # Unknown flags may contain credentials. Never repeat their values.
        self.exit(2, '{"result":"FAIL","reason":"invalid_arguments"}\n')


def main():
    p = Parser(description=__doc__, allow_abbrev=False)
    p.add_argument("--exe", type=Path, default=Path("CorgiDesk.exe"))
    p.add_argument("--out", type=Path, help="New JSON file, refuses overwrite")
    p.add_argument("--live", action="store_true", help="Enable a hardware run")
    p.add_argument("--dedicated", action="store_true", help="Both hosts exclusive and attended")
    p.add_argument("--lock", action="store_true", help="Request Mac lock after reconnect")
    args = p.parse_args()
    report = Report(args.live, args.lock)
    outfile = None
    try:
        if args.out:
            if args.out.suffix.lower() != ".json":
                raise ValueError()
            outfile = args.out.open("x", encoding="utf-8")
    except (ValueError, OSError):
        print(json.dumps({"result": "FAIL", "reason": "report_not_creatable"}))
        return 1
    try:
        run(args, report)
    except (Exception, KeyboardInterrupt) as exc:
        if not any(s["status"] == "FAIL" for s in report.steps.values()):
            report.steps["cleanup"] = {"status": "FAIL", "reason": type(exc).__name__}
    code = report.complete()
    data = json.dumps(report.data, ensure_ascii=True, indent=2)
    print(data)
    if outfile:
        try:
            with outfile:
                outfile.write(data + "\n")
        except OSError:
            print("JSON file write failed. See stdout.", file=sys.stderr)
            return 1
    return code


if __name__ == "__main__":
    sys.exit(main())
