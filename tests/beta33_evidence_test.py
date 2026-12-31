"""Synthetic records only. These tests never open a desktop or connect to a host."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import beta33_evidence as audit
import beta33_timing as timing
import win10_public as win


def sample():
    report = win.Report(True, True)
    steps = report.steps
    for name in win.STEPS:
        steps[name] = dict(status="PASS")
    steps["artifact"].update(sha256=win.SHA)
    steps["isolation"].update(profile="temporary", desktop="private", route="ssh_loopback_5900",
                              win10_build=19045, macos="27.3.1")
    for index, name in enumerate(("login", "relogin"), 1):
        steps[name].update(round=index, encrypted=True, original_viewer=True)
    for name in ("first_frame", "reconnect_frame"):
        steps[name].update(width=1920, height=1080, drawn=1, published=1, submit_to_view_ms=501.3)
    steps["ime"].update(method="WM_IME_CHAR", exact_once=True)
    upload = "CorgiDesk 回归 ".encode() + b"a" * 128
    for name, data in (("ime", win.SAMPLE.encode()), ("upload", upload),
                       ("download", upload + b"\nMac return " + b"b" * 32)):
        steps[name].update(bytes=len(data), sha256=win.digest(data))
    steps["disconnect"].update(lock_flag=False, delayed_lock_flag=False, password_empty=True)
    steps["final_disconnect"].update(lock_flag=True, password_empty=True)
    steps["lock_request"].update(confirmed_in_viewer=True, before_flag=False)
    steps["lock_observed"].update(lock_flag=True)
    steps["lock_after_disconnect"].update(samples=[True] * 4)
    steps["cleanup"].update(viewer=True, mac=True, local=True)
    report.complete()
    return report.data


class EvidenceTests(unittest.TestCase):
    def test_full_record_only_proves_consistency(self):
        result = audit.hardware(sample())
        self.assertEqual(result["route"], "ssh_loopback_5900")
        self.assertEqual(result["status"], "PASS")

    def test_pass_label_cannot_hide_missing_or_contradictory_proof(self):
        for step, change in [
            ("artifact", {"sha256": timing.COUNTER}),
            ("isolation", {"route": "direct"}),
            ("isolation", {"win10_build": 26100}),
            ("isolation", {"desktop": "interactive"}),
            ("login", {"encrypted": False}),
            ("relogin", {"round": 1}),
            ("first_frame", {"drawn": 0}),
            ("reconnect_frame", {"submit_to_view_ms": float("nan")}),
            ("ime", {"sha256": win.digest(win.SAMPLE.encode() * 2)}),
            ("upload", {"bytes": 0}),
            ("download", {"sha256": sample()["steps"]["upload"]["sha256"]}),
            ("disconnect", {"password_empty": False}),
            ("final_disconnect", {"lock_flag": False}),
            ("lock_request", {"confirmed_in_viewer": False}),
            ("lock_after_disconnect", {"samples": [True, True, False, True]}),
            ("lock_observed", {"lock_flag": 1}),
            ("cleanup", {"mac": False}),
        ]:
            with self.subTest(step=step, change=change):
                data = sample()
                data["steps"][step].update(change)
                with self.assertRaises(ValueError):
                    audit.hardware(data)

    def test_offline_is_a_skip_even_with_matching_exe(self):
        report = win.Report(False, False)
        with report.step("artifact") as row:
            row["sha256"] = win.SHA
        report.complete()
        self.assertEqual(audit.hardware(report.data)["status"], "SKIP")
        report.data["result"] = "PASS"
        with self.assertRaises(ValueError):
            audit.hardware(report.data)

    def test_lock_not_tested_is_not_a_pass(self):
        data = sample()
        data.update(lock_opt_in=False, result="INCOMPLETE")
        for name in win.LOCK:
            data["steps"][name] = {"status": "SKIP", "reason": "lock_not_enabled"}
        with self.assertRaisesRegex(ValueError, "final_disconnect"):
            audit.hardware(data)
        data["steps"]["final_disconnect"]["lock_flag"] = False
        self.assertEqual(audit.hardware(data)["status"], "SKIP")

    def test_synthetic_reconnect_checks_new_pixels_and_denies_mac_claims(self):
        data = dict(result="PASS", mode="synthetic_loopback", exe_sha256=win.SHA,
                    profile_removed=True, same_process=True, ime_wire="PASS", lock_chord="PASS",
                    mac_document="SKIP", mac_lock="SKIP", mac_transfer="SKIP",
                    rounds=[dict(width=640, height=360, drawn=1, published=1, submit_to_view_ms=5,
                                 center_bgr=color, key_events=count, password_empty=True)
                            for color, count in (("302010", 8), ("102070", 6))])
        self.assertEqual(audit.loopback(data)["status"], "PASS")
        for key, value in (("mac_lock", "PASS"), ("same_process", False), ("exe_sha256", timing.COUNTER)):
            with self.subTest(key=key), self.assertRaises(ValueError):
                audit.loopback(dict(data, **{key: value}))
        data["rounds"][1]["center_bgr"] = data["rounds"][0]["center_bgr"]
        with self.assertRaisesRegex(ValueError, "pixels"):
            audit.loopback(data)

    def test_loopback_must_not_be_hardware(self):
        data = sample()
        data["mode"] = "synthetic_loopback"
        with self.assertRaises(ValueError):
            audit.hardware(data)

    def test_cli_skip_failure_and_no_overwrite(self):
        with tempfile.TemporaryDirectory() as name:
            root = Path(name)
            out = root / "out.json"
            def run(*args):
                return subprocess.run([sys.executable, "-B", audit.__file__, *args],
                                      capture_output=True, cwd=root, timeout=15)
            self.assertEqual(run("--require-complete", "--out", out).returncode, 2)
            self.assertEqual(json.loads(out.read_bytes())["status"], "SKIP")
            saved = out.read_bytes()
            self.assertNotEqual(run("--out", out).returncode, 0)
            self.assertEqual(saved, out.read_bytes())
            bad = root / "SENSITIVE.json"
            bad.write_text('{"version":"SENSITIVE"}')
            result = run("--win10", bad)
            self.assertEqual(result.returncode, 1)
            self.assertNotIn(b"SENSITIVE", result.stdout + result.stderr)


class TimingTests(unittest.TestCase):
    def test_repeated_paints_and_unknowns_do_not_count(self):
        self.assertEqual(timing.changes([(-0.1, "4"), (0.01, "4"), (0.5, ""), (1.1, "4"),
                                         (1.2, "5"), (2.1, "6")]), ([1.2, 2.1], None))

    def test_first_marker_without_lead_in_splits_the_gap(self):
        moves, first = timing.changes([(0.1, ""), (0.5, "7"), (3.0, "8")])
        self.assertEqual(moves, [3.0])
        self.assertEqual(timing.max_gap(moves, first), 3000)

    def test_unreadable_is_not_zero(self):
        self.assertEqual(timing.validity(10, 5, True), "unreadable")
        self.assertEqual(timing.validity(1, 0, True), "unreadable")
        self.assertEqual(timing.validity(0, 0, False), "unreadable")
        self.assertEqual(timing.validity(0, 0, True), "no_updates")
        self.assertEqual(timing.validity(10, 4, False), "measured")

    def test_same_preset_retried_counts_once_but_auto_is_a_separate_choice(self):
        rows = [dict(client="win", session=s, mac_pixels="1280x720", key_ms="", key_n="0",
                     requested=p, selected="balanced")
                for s, p in (("first", "balanced"), ("retry", "balanced"), ("auto", "auto"))]
        valid = {timing.group_id(row): timing.SCENES for row in rows}
        valid[timing.group_id(rows[2])] = {"video"}
        counts = timing.summary("tcp", rows, valid)
        self.assertEqual((counts["complete"], counts["partial"]), (1, 1))

    def test_complementary_incomplete_runs_never_make_a_complete_run(self):
        rows = [dict(client="win", session=s, mac_pixels="1280x720", key_ms="", key_n="0",
                     requested="auto") for s in ("first", "retry")]
        valid = {timing.group_id(rows[0]): {"scroll"}, timing.group_id(rows[1]): {"video", "window"}}
        self.assertEqual(timing.summary("tcp", rows, valid)["complete"], 0)

    def test_six_seconds_without_updates_needs_two_sided_evidence(self):
        row = dict(scene="video", seconds="6", draws="0", invalid="0", has_lead_in="0",
                   alive="1", tcp_tx_delta="0", marker_pre="8", marker_post="10", validity="no_updates",
                   each_second="0 0 0 0 0 0", changes="0", fps="0.0", gap_ms="6000.0",
                   transport="tcp", requested="local", selected="local", mac_pixels="1280x720",
                   rx="1280x720", request_Hz="75", mac_Hz="60", scale="1")
        group = dict(row, video="0.0", video_gap="6000.0")
        self.assertEqual(timing.verify_scene(row, [], group), "no_updates")
        with self.assertRaisesRegex(ValueError, "scene stopped"):
            timing.verify_scene(dict(row, alive=""), [], group)
        for key in ("marker_post", "tcp_tx_delta", "marker_pre"):
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, "validity"):
                timing.verify_scene(dict(row, **{key: ""}), [], group)

    def test_unverified_archive_is_never_imported(self):
        with tempfile.TemporaryDirectory() as d:
            wrong = Path(d) / "report.zip"
            wrong.write_bytes(b"edited")
            with self.assertRaisesRegex(ValueError, "archive"):
                timing.replay(wrong)


if __name__ == "__main__":
    unittest.main()
