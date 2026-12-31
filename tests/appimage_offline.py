"""Run a packaged client under xvfb-run inside a fresh --network=none container."""
import hashlib
import os
from pathlib import Path
import signal
import socket
import subprocess
import sys
import tempfile
import time


def run(*args):
    return subprocess.check_output(args, text=True, timeout=5).strip()


def window(group):
    result = subprocess.run(["xdotool", "search", "--onlyvisible", "--name", "^CorgiDesk$"],
                            text=True, stdout=subprocess.PIPE, timeout=2)
    for xid in result.stdout.split():
        pid = int(run("xdotool", "getwindowpid", xid))
        # The type-2 runtime may fork. Accept only our process group and payload.
        exe = Path(f"/proc/{pid}/exe").resolve()
        if os.getpgid(pid) != group or not str(exe).endswith("/usr/bin/CorgiDesk"):
            continue
        geometry = dict(row.split("=", 1) for row in run("xdotool", "getwindowgeometry", "--shell", xid).splitlines())
        if int(geometry["WIDTH"]) >= 600 and int(geometry["HEIGHT"]) >= 350:
            return xid
    return None


def capture(xid, screenshot):
    run("import", "-window", xid, "-silent", str(screenshot))
    colors = int(run("identify", "-format", "%k", screenshot))
    deviation = float(run("convert", screenshot, "-colorspace", "Gray", "-format",
                          "%[fx:standard_deviation]", "info:"))
    return colors >= 16 and 0.02 <= deviation <= 1, colors, deviation


def smoke(app, screenshot):
    if {name for _, name in socket.if_nameindex()} != {"lo"}:
        raise RuntimeError("Use Docker --network=none")
    if os.geteuid() == 0:
        raise RuntimeError("Use an unprivileged container user")
    print(app.name, hashlib.sha256(app.read_bytes()).hexdigest(), flush=True)
    with tempfile.TemporaryDirectory() as home:
        env = dict(PATH="/usr/bin:/bin", HOME=home, XDG_RUNTIME_DIR=home, LANG="C", LC_ALL="C",
                   DISPLAY=os.environ["DISPLAY"], XAUTHORITY=os.environ["XAUTHORITY"],
                   QT_QPA_PLATFORM="xcb", LD_BIND_NOW="1")
        start = time.monotonic()
        proc = subprocess.Popen([app, "--appimage-extract-and-run"], env=env, cwd=home, start_new_session=True)
        try:
            while True:
                if proc.poll() is not None:
                    raise RuntimeError(f"AppImage exited early: {proc.returncode}")
                xid = window(proc.pid)
                if time.monotonic() - start > 30:
                    raise TimeoutError("No visible CorgiDesk main window within 30 seconds")
                if xid:
                    painted, colors, deviation = capture(xid, screenshot)
                    elapsed = time.monotonic() - start
                    if elapsed > 30:
                        raise TimeoutError("No nonblank main window within 30 seconds")
                    if painted:
                        break
                time.sleep(0.25)
            print(f"Nonblank main window in {elapsed:.2f}s, {colors} colors, deviation {deviation}", flush=True)
            # Catch the original early-exit case even when the first frame appears quickly.
            for _ in range(12):
                time.sleep(1)
                if proc.poll() is not None or window(proc.pid) != xid:
                    raise RuntimeError("CorgiDesk closed or lost its window")
            painted, colors, deviation = capture(xid, screenshot)
            if not painted:
                raise RuntimeError(f"Possibly blank window: {colors} colors, deviation {deviation}")
            if proc.poll() is not None or window(proc.pid) != xid:
                raise RuntimeError("Window disappeared during capture")
            print(f"Offline startup passed: {screenshot}, {colors} colors, deviation {deviation}")
        finally:
            try:
                os.killpg(proc.pid, signal.SIGTERM)
                proc.wait(timeout=3)
            except (ProcessLookupError, subprocess.TimeoutExpired):
                pass
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            proc.wait(timeout=3)


if __name__ == "__main__":
    smoke(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
