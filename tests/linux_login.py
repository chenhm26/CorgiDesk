"""Use a fresh session bus and a disposable keyring. Never inherit a user's login collection."""
from contextlib import closing
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import subprocess
import sys

from loopback import listener, rect, secure_desktop, update


def login(binary):
    with closing(listener()) as server:
        server.settimeout(3)
        proc = subprocess.Popen([binary, str(server.getsockname()[1])])
        try:
            with closing(server.accept()[0]) as probe:
                probe.settimeout(4)
                probe.sendall(b"RFB 003.889\n")
                assert not probe.recv(32), "Probe sent client data"
            for _ in range(2):
                with closing(server.accept()[0]) as peer:
                    peer.settimeout(6)
                    stream = secure_desktop(peer, "mac", 80, 60, commands={31, 33, 34}, clipboard=True)
                    stream.sendall(update(rect(0, 0, 80, 60, 0, bytes(80 * 60 * 4))))
                    while stream.recv(1024):
                        pass
            assert proc.wait(5) == 0
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "--isolated":
        assert os.environ["CORGIDESK_TEST_KEYRING"] == "disposable"
        subprocess.run(["gnome-keyring-daemon", "--unlock", "--components=secrets"],
                       input=b"temporary", stdout=subprocess.DEVNULL, check=True)
        subprocess.run([sys.argv[2], "isolated-keyring"], check=True, timeout=10)
        login(sys.argv[3])
    else:
        with TemporaryDirectory() as folder:
            env = dict(HOME=folder, XDG_RUNTIME_DIR=folder, XDG_CONFIG_HOME=folder,
                       XDG_DATA_HOME=folder, XDG_CACHE_HOME=folder, PATH=os.environ["PATH"],
                       QT_QPA_PLATFORM="offscreen", LANG="C.UTF-8", PYTHONDONTWRITEBYTECODE="1",
                       CORGIDESK_TEST_KEYRING="disposable")
            subprocess.run(["dbus-run-session", "--", sys.executable, str(Path(__file__).resolve()),
                            "--isolated", *sys.argv[1:]], env=env, check=True, timeout=25)
