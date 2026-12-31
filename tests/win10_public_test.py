"""Offline checks only. No viewer, network, SSH, or host GUI needed."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

import win10_public as win
import win10_mac as mac


LISTEN = "tcp46 0 0 *.5900 *.* LISTEN\n"
LOCAL = "tcp4 0 0 127.0.0.1.5900 127.0.0.1.51111 ESTABLISHED\n"
OTHER = "tcp4 0 0 192.0.2.5.5900 192.0.2.3.51111 ESTABLISHED\n"
ROW = dict(kCGSSessionOnConsoleKey=True, kCGSSessionUserIDKey=501, kCGSessionLoginDoneKey=True)
EN = """CorgiDesk 0.14.0-beta.33    Windows 10.0.19045 x64
Share Mac screen · Balanced    OK

Desktop time    0 s    1920 × 1080    Local zoom 100%
Published 3    Windows drawn 2"""
ZH = """CorgiDesk 0.14.0-beta.33    Windows 10.0.19045 x64
共享原屏 · 均衡    OK

桌面时长    2 s    3840 × 2160    本机缩放 100%
提交画面 8    Windows 已绘制 4"""
HEADING = "Desktop encrypted. The identity of this Mac is unverified."


class Guards(unittest.TestCase):
    def test_locked_only_on_explicit_flag(self):
        self.assertFalse(mac.lock_flag([ROW], 501))
        self.assertTrue(mac.lock_flag([dict(ROW, CGSSessionScreenIsLocked=True)], 501))
        for rows in ([], [ROW, ROW], [{}], [dict(ROW, CGSSessionScreenIsLocked="1")]):
            with self.assertRaises(mac.Stop):
                mac.lock_flag(rows, 501)
        with self.assertRaises(mac.Stop):
            mac.lock_flag([ROW], 502)

    def test_isolated_ssh_config(self):
        config = "Host corgidesk-win10\n HostName 192.0.2.5\n User tester\n"
        win.validate_config(config)
        for line in ("ProxyCommand example", "LocalForward a b", "Host *", "User other",
                     "ControlPath /tmp/a", "Include other", "StrictHostKeyChecking no"):
            with self.assertRaises(win.Block):
                win.validate_config(config + line)

    def test_existing_connections(self):
        self.assertIsNone(mac.screen_peer(LISTEN))
        self.assertEqual(mac.screen_peer(LISTEN + LOCAL), "127.0.0.1.51111")
        for table in ("", LISTEN + OTHER, LISTEN + LOCAL + LOCAL, LISTEN + "tcp4 0",
                      LISTEN + LOCAL.replace("ESTABLISHED", "SYN_RECEIVED")):
            with self.assertRaises(mac.Stop):
                mac.screen_peer(table)

    def test_client_pid_and_port(self):
        loop = "127.0.0.1"
        listener = (2, loop, 50201, "0.0.0.0", 0, 333)
        client = (5, loop, 50142, loop, 50201, 444)
        ssh = (5, loop, 50201, loop, 50142, 333)
        win.owns([listener], 50201, 333)
        win.owns([listener, client, ssh], 50201, 333, 444)
        for rows in ([], [listener, client], [listener, client, client, ssh], [listener, ssh]):
            with self.assertRaises(win.Block):
                win.owns(rows, 50201, 333, 444)
        with self.assertRaises(win.Block):
            win.owns([listener, client, ssh], 50201, 333)
        with self.assertRaises(win.Block):
            win.owns([listener, client, ssh], 50201, 333, 445)

    def test_before_lock_must_have_both_optins_and_recent_connection(self):
        witness = mac.Witness(Path("."), False)
        witness.origin = "127.0.0.1.51111"
        witness.round = 2
        witness.expected = dict(a=1, b=2, c=3)
        with patch.object(mac, "peer", return_value=witness.origin), patch.object(mac, "locked", return_value=False):
            with self.assertRaises(mac.Stop):
                witness.step("before_lock")
            witness.allow_lock = True
            self.assertEqual(witness.step("before_lock"), {})
            witness.origin = "other"
            with self.assertRaises(mac.Stop):
                witness.step("before_lock")

    def test_windows_version(self):
        v = SimpleNamespace(major=10, minor=0, build=19045, product_type=1)
        win.check_platform(v, 64)
        for build, kind, bits in [(22631,1,64), (19045,3,64), (19045,1,32)]:
            v.build, v.product_type = build, kind
            with self.assertRaises(win.Block):
                win.check_platform(v, bits)

    def test_frame_bilingual(self):
        self.assertEqual(win.diagnostics(HEADING, EN)["width"], 1920)
        self.assertEqual(win.diagnostics("桌面已加密。", ZH)["height"], 2160)
        self.assertIsNone(win.diagnostics(HEADING, EN.replace("drawn 2", "drawn 0")))
        self.assertIsNone(win.diagnostics(HEADING, EN.replace("Published 3", "Published 0")))
        self.assertIsNone(win.diagnostics(HEADING, EN.replace("1920", "0")))
        for bad in (EN.replace("OK", "PAUSED"), EN.replace(".33", ".31"), EN.replace("Share", "Virtual")):
            with self.assertRaises(win.Block):
                win.diagnostics(HEADING, bad)
        with self.assertRaises(win.Block):
            win.diagnostics("Disconnected", EN)

    def test_refuse_mismatched_lock_setting(self):
        w = win.Witness.__new__(win.Witness)
        w.read = Mock(return_value={"version": 1, "lock": False})
        with self.assertRaisesRegex(win.Block, "lock_mode_mismatch"):
            w.pair(True)

    def finish_tunnel(self, *wait_results):
        witness = win.Witness.__new__(win.Witness)
        witness.proc = Mock()
        witness.proc.wait.side_effect = wait_results
        witness.paired, witness.closed = True, False
        witness.call = Mock(return_value={"cleaned": True})
        return witness.finish()

    def test_unexpected_tunnel_exit_does_not_pass_cleanup(self):
        self.assertFalse(self.finish_tunnel(1))

    def test_force_stopped_tunnel_does_not_pass_cleanup(self):
        self.assertFalse(self.finish_tunnel(subprocess.TimeoutExpired("test", 3), 0))

    def test_normal_tunnel_cleanup(self):
        self.assertTrue(self.finish_tunnel(0))

    def test_ime_duplicates(self):
        sample = win.SAMPLE.encode()
        for received in (sample * 2, sample[:-1], sample + b"\n", b""):
            with self.assertRaises(win.Block):
                win.check_hash(dict(bytes=len(received), sha256=win.digest(received)), sample)

    def test_file_roundtrip_and_cleanup(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d) / "unique"
            root.mkdir()
            w = mac.Witness(root, False)
            w.active = Mock()
            data = b"from Windows"
            w.up.write_bytes(data)
            win.check_hash(w.step("upload"), data)
            with patch.object(mac, "board", side_effect=["22", "cleared"]):
                result = w.step("return")
                win.check_hash(result, w.back.read_bytes())
                with self.assertRaises(win.Block):
                    win.check_hash(result, data)
                w.step("clear")
            self.assertTrue(w.cleanup())
            self.assertFalse(root.exists())

    def test_keep_unknown_file(self):
        with tempfile.TemporaryDirectory() as d:
            w = mac.Witness(Path(d), False)
            w.expected[w.up] = win.digest(b"owned")
            w.up.write_bytes(b"foreign")
            self.assertFalse(w.cleanup())
            self.assertEqual(w.up.read_bytes(), b"foreign")

    def test_report_hides_exceptions(self):
        r = win.Report(True, True)
        with self.assertRaises(RuntimeError):
            with r.step("login"):
                raise RuntimeError("EXAMPLE-SECRET")
        self.assertEqual(r.complete(), 1)
        self.assertNotIn("EXAMPLE-SECRET", json.dumps(r.data))
        self.assertEqual(r.steps["first_frame"]["status"], "SKIP")

    def test_wrong_exe_no_network(self):
        with tempfile.TemporaryDirectory() as d:
            exe = Path(d) / "CorgiDesk.exe"
            exe.write_bytes(b"not-an-exe")
            with patch.object(win, "Witness") as ssh, self.assertRaises(win.Block):
                win.run(SimpleNamespace(exe=exe, live=True, lock=True), win.Report(True, True))
            ssh.assert_not_called()

    def test_offline_only(self):
        with tempfile.TemporaryDirectory() as d:
            exe = Path(d) / "CorgiDesk.exe"
            exe.write_bytes(b"test-only")
            r = win.Report(False, False)
            with patch.object(win, "SHA", win.file_sha(exe)), patch.object(win, "Witness") as ssh:
                win.run(SimpleNamespace(exe=exe, live=False, lock=False), r)
            ssh.assert_not_called()
            self.assertEqual(r.complete(), 0)
            self.assertEqual(r.data["result"], "OFFLINE_ONLY")
            self.assertEqual(r.steps["login"]["status"], "SKIP")

    def test_cli_no_secret_echo_or_overwrite(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "out.json"
            out.write_text("keep")
            for options in (["--out", str(out)], ["--password", "EXAMPLE-SECRET"]):
                r = subprocess.run([sys.executable, win.__file__, *options], capture_output=True)
                self.assertNotEqual(r.returncode, 0)
                self.assertNotIn(b"EXAMPLE-SECRET", r.stdout + r.stderr)
            self.assertEqual(out.read_text(), "keep")


class Flow(unittest.TestCase):
    def setup_flow(self, lock=True):
        self.report = win.Report(True, lock)
        for name in ("artifact", "isolation", "cleanup"):
            with self.report.step(name):
                pass
        self.v, self.w = Mock(), Mock()
        self.v.connect.return_value = (1200, 71)
        self.v.disconnect.side_effect = [False, True]
        for name in ("ime", "upload", "download", "frame"):
            getattr(self.v, name).return_value = {}
        self.v.guard.return_value = self.w.call.return_value = {"lock_flag": True}

    @patch("win10_public.time.sleep")
    def test_full_simulation(self, _):
        self.setup_flow()
        win.exercise(self.report, self.v, self.w)
        self.assertEqual(self.report.complete(), 0)
        self.assertEqual(self.v.connect.call_count, 2)
        self.assertFalse(self.report.steps["disconnect"]["lock_flag"])
        self.assertEqual(self.w.call.call_count, 4)

    def test_omitted_lock_not_pass(self):
        self.setup_flow(False)
        win.exercise(self.report, self.v, self.w)
        self.v.request_lock.assert_not_called()
        self.assertEqual(self.report.complete(), 2)
        self.assertEqual(self.report.steps["lock_after_disconnect"]["status"], "SKIP")

    @patch("win10_public.time.sleep")
    def test_lost_lock(self, _):
        self.setup_flow()
        self.w.call.return_value = {"lock_flag": False}
        with self.assertRaises(win.Block):
            win.exercise(self.report, self.v, self.w)
        self.assertEqual(self.report.complete(), 1)
        self.assertEqual(self.report.steps["lock_after_disconnect"]["status"], "FAIL")

    def test_shortcut_without_evidence(self):
        self.setup_flow()
        with patch.object(win, "until", side_effect=win.Block("lock_not_seen")), self.assertRaises(win.Block):
            win.exercise(self.report, self.v, self.w)
        self.assertEqual(self.report.steps["lock_request"]["status"], "PASS")
        self.assertEqual(self.report.steps["lock_observed"]["status"], "FAIL")
        self.assertEqual(self.report.steps["lock_after_disconnect"]["status"], "SKIP")

    def test_login_failure_stops(self):
        self.setup_flow()
        self.v.connect.side_effect = win.Block("no_desktop_or_login_denied")
        with self.assertRaises(win.Block):
            win.exercise(self.report, self.v, self.w)
        self.assertEqual(self.v.connect.call_count, 1)
        self.v.ime.assert_not_called()
        self.v.request_lock.assert_not_called()
        self.assertEqual(self.report.complete(), 1)


if __name__ == "__main__":
    unittest.main()
