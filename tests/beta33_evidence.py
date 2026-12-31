"""Validate the supplied beta.33 evidence offline. Never starts a client or a Mac session."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import subprocess
import sys
import zipfile

import beta33_timing
import win10_public as win

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import verify_release

SIGNER = "0EAEF453DB88BA45E1523C50A86D7B42D372114F"
TAG = "CorgiDesk-v" + win.VERSION
WINDOWS = TAG + "-windows-x64.zip"
PINNED = {
    "CorgiDesk.exe": win.SHA,
    WINDOWS: "4e2e867dea1241da27228f19474bfeb7b1eab0bb47bfa8eab5e485eb556aefa0",
    TAG + "-linux-x86_64.deb": "2ec785fe316006bd18ef27df2172b7e9a8cd1e1cb8c0cd8a8e74e87983890229",
    TAG + "-linux-x86_64.AppImage": "050cecde988f40cb4113803da28cce0db021ce27f30e00be7b5ecd65c0c4dcfa",
}


class Invalid(ValueError):
    """Reason codes must not contain any input text or paths."""


def require(condition, field):
    if not condition:
        raise Invalid(field)


def assets(folder):
    names = verify_release.verify(folder, SIGNER, public_only=True)
    names += verify_release.verify_linux(folder, SIGNER, TAG)
    require(set(names) == set(PINNED), "release_files")
    for name, expected in PINNED.items():
        require(win.file_sha(folder / name) == expected, "wrong_build")
    with zipfile.ZipFile(folder / WINDOWS) as bundle:
        members = [n for n in bundle.namelist() if n.split("/")[-1].lower() == "corgidesk.exe"]
        require(len(members) == 1 and hashlib.sha256(bundle.read(members[0])).hexdigest() == win.SHA,
                "packaged_exe")
    return dict(status="PASS", fingerprint=SIGNER, sha256=PINNED, packaged_exe="PASS")


def frame(row, name):
    for field in ("width", "height", "drawn", "published"):
        require(type(row.get(field)) is int and row[field] > 0, name)
    ms = row.get("submit_to_view_ms")
    require(type(ms) in (int, float) and math.isfinite(ms) and ms > 0, name)


def loopback(data):
    require(data["mode"] == "synthetic_loopback" and data["result"] == "PASS"
            and data["exe_sha256"] == win.SHA, "loopback_identity")
    require(data["same_process"] is True and data["profile_removed"] is True, "loopback_cleanup")
    require(data["ime_wire"] == data["lock_chord"] == "PASS"
            and data["mac_document"] == data["mac_transfer"] == data["mac_lock"] == "SKIP", "scope")
    require(len(data["rounds"]) == 2, "rounds")
    for row, color, events in zip(data["rounds"], ("302010", "102070"), (8, 6)):
        frame(row, "synthetic_frame")
        require((row["width"], row["height"], row["center_bgr"]) == (640, 360, color), "pixels")
        require(row["key_events"] == events and row["password_empty"] is True, "events")
    return dict(status="PASS", mode="synthetic_loopback", exe_sha256=win.SHA, same_process=True,
                frames=2, ime_events=8, lock_chord_events=6, mac="SKIP")


def verify_transfers(steps):
    ime = steps["ime"]
    raw = win.SAMPLE.encode()
    require(ime["method"] == "WM_IME_CHAR" and ime["exact_once"] is True
            and ime["bytes"] == len(raw) and ime["sha256"] == win.digest(raw), "ime")
    size = len("CorgiDesk 回归 ".encode()) + 128
    for name, length in (("upload", size), ("download", size + len(b"\nMac return ") + 32)):
        row = steps[name]
        require(row["bytes"] == length and re.fullmatch("[0-9a-f]{64}", row["sha256"]), name)
    require(steps["upload"]["sha256"] != steps["download"]["sha256"], "stale_download")


def verify_disconnects(steps, lock):
    first, last = steps["disconnect"], steps["final_disconnect"]
    require(first["password_empty"] is True and first["lock_flag"] is False
            and first["delayed_lock_flag"] is False, "disconnect")
    require(last["password_empty"] is True and last["lock_flag"] is lock, "final_disconnect")
    if lock:
        request = steps["lock_request"]
        require(request["confirmed_in_viewer"] is True and request["before_flag"] is False, "lock_request")
        require(steps["lock_observed"]["lock_flag"] is True, "lock_observed")
        samples = steps["lock_after_disconnect"]["samples"]
        require(len(samples) == 4 and all(v is True for v in samples), "lock_after_disconnect")


def hardware(data):
    require(type(data["schema"]) is int and data["schema"] == 1 and data["version"] == win.VERSION
            and data["expected_sha256"] == win.SHA and data["physical_unlock_authentication"] == "NOT_TESTED",
            "report_identity")
    steps, lock = data["steps"], data["lock_opt_in"]
    require(set(steps) == set(win.STEPS) and type(lock) is bool, "steps")
    require(steps["artifact"]["status"] == "PASS" and steps["artifact"]["sha256"] == win.SHA, "artifact")
    if data["mode"] == "offline":
        require(data["result"] == "OFFLINE_ONLY" and not lock
                and all(steps[k]["status"] == "SKIP" for k in win.STEPS if k != "artifact"), "offline")
        return dict(status="SKIP", artifact="PASS", reason="offline_only", skipped_steps=len(steps) - 1)
    require(data["mode"] == "hardware", "hardware_only")
    for name in win.STEPS:
        row = steps[name]
        if not lock and name in win.LOCK:
            require(row["status"] == "SKIP" and row["reason"] == "lock_not_enabled", name)
        else:
            require(row["status"] == "PASS", name)
    require(data["result"] == ("PASS" if lock else "INCOMPLETE"), "result")
    env = steps["isolation"]
    require(env["profile"] == "temporary" and env["desktop"] == "private"
            and env["route"] == "ssh_loopback_5900" and type(env["win10_build"]) is int
            and 10240 <= env["win10_build"] < 22000
            and re.fullmatch(r"[0-9]+(?:\.[0-9]+){1,2}", env["macos"]), "isolation")
    for number, (login, view) in enumerate((("login", "first_frame"), ("relogin", "reconnect_frame")), 1):
        row = steps[login]
        require(type(row["round"]) is int and row["round"] == number and row["encrypted"] is True
                and row["original_viewer"] is True, login)
        frame(steps[view], view)
    verify_transfers(steps)
    verify_disconnects(steps, lock)
    require(all(steps["cleanup"][k] is True for k in ("mac", "viewer", "local")), "cleanup")
    return dict(status="PASS" if lock else "SKIP", route=env["route"], win10_build=env["win10_build"],
                macos=env["macos"], scope="record_consistency", lock="PASS" if lock else "SKIP")


def audit(path, reader):
    if path is None:
        return dict(status="SKIP", reason="not_supplied")
    try:
        if reader in (hardware, loopback):
            return reader(json.loads(path.read_text(encoding="utf-8-sig")))
        return reader(path)
    except Invalid as exc:
        return dict(status="FAIL", reason=str(exc))
    except (OSError, ValueError, KeyError, TypeError, OverflowError, subprocess.SubprocessError,
            zipfile.BadZipFile) as exc:
        return dict(status="FAIL", reason=type(exc).__name__)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    checks = {"assets": assets, "loopback": loopback, "performance": beta33_timing.replay, "win10": hardware}
    for key in checks:
        parser.add_argument("--" + key, type=Path)
    parser.add_argument("--out", type=Path, help="new file only, otherwise print JSON")
    parser.add_argument("--require-complete", action="store_true", help="exit 2 if any check is skipped")
    args = parser.parse_args()
    matrix = {key: audit(getattr(args, key), fn) for key, fn in checks.items()}
    states = {row["status"] for row in matrix.values()}
    result = next(k for k in ("FAIL", "SKIP", "PASS") if k in states)
    report = dict(schema=1, version=win.VERSION, status=result, checks=matrix)
    output = json.dumps(report, indent=2) + "\n"
    if args.out:
        try:
            with args.out.open("x", encoding="utf-8", newline="\n") as file:
                file.write(output)
        except OSError:
            print("Cannot create new output file", file=sys.stderr)
            return 1
    else:
        print(output, end="")
    return {"FAIL": 1, "SKIP": 2 if args.require_complete else 0, "PASS": 0}[result]


if __name__ == "__main__":
    sys.exit(main())
