"""Offline update flow. Only the test executable links the in-memory release provider."""
from contextlib import closing
from pathlib import Path
import sys
import tempfile
import time

from loopback import listener
from shortcuts_ui import active_desktop
from tabs_ui import letter, tap, visible
from ui_smoke import (WM_KEYDOWN, WM_KEYUP, fill, find_viewer, home_click, key, menu_items, owned_dialog,
                      post_button, quiet_environment, send, snapshot, user, value_of, wait_for, wait_for_desktop,
                      wait_for_keyboard)
from ui_viewer import launch_viewer


def button(d, number):
    control = user.GetDlgItem(d, number)
    assert control and user.IsWindowVisible(control) and user.IsWindowEnabled(control), number
    user.PostMessageW(control, 0xf5, 0, 0)


def open_panel(win, tabbed=False):
    menu_items(win, "help", select=513)
    about = owned_dialog(win, 301)
    assert user.GetDlgItem(about, 303), "About must provide a local update control"
    button(about, 304)
    wait_for(lambda: "Changelog" in value_of(user.GetDlgItem(about, 301)))
    assert "](https://" not in value_of(user.GetDlgItem(about, 301))
    button(about, 305)
    wait_for(lambda: "0EAE F453" in value_of(user.GetDlgItem(about, 301)))
    guide = value_of(user.GetDlgItem(about, 301))
    assert "](https://" not in guide and "python tools/verify_release.py" in guide
    button(about, 303)
    return owned_dialog(win, 1101)


def label(d, i=401):
    return value_of(user.GetDlgItem(d, i))


def check_notes(panel):
    body = label(panel, 402)
    assert "重试 文件夹，见说明" in body and "Retry folders. See guide." in body
    assert not any(noise in body for noise in ("https://", "**", "## ", "app.zip", "`"))
    # Keep both sections, with the active language visible first.
    assert (body.index("File management") < body.index("文件管理")) == ("Release notes" in body)


def exercise(proc, root):
    win = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(win, 101))
    time.sleep(0.12)
    panel = open_panel(win)
    check = root / "checked"
    assert not check.exists() and "GitHub" in label(panel, 402)
    assert not send(user.GetDlgItem(panel, 1101), 0xf0, 0, 0)
    snapshot(panel, "updates-manual")
    button(panel, 1)
    wait_for(lambda: "99.0.0" in label(panel))
    assert check.exists()
    check_notes(panel)
    snapshot(panel, "updates-offer-first-language")
    button(panel, 1104)  # Later never downloads.
    wait_for(lambda: not user.IsWindow(panel))
    assert not (root / "downloaded").exists()
    home_click(win, "language")
    menu_items(win, "settings", select=87)
    panel = owned_dialog(win, 1101)
    check_notes(panel)
    button(panel, 1101)
    wait_for(lambda: user.IsWindowEnabled(user.GetDlgItem(panel, 1102)))
    button(panel, 1102)
    wait_for(lambda: "Updates=2" in (root / "preferences.ini").read_text(encoding="ascii"))
    snapshot(panel, "updates-offer")
    button(panel, 1103)
    wait_for(lambda: (root / "downloaded").exists())
    wait_for(lambda: "Cancel update" in label(panel, 1104) or "取消更新" in label(panel, 1104))
    button(panel, 1104)
    wait_for(lambda: not user.IsWindow(panel))
    send(win, 0x10, 0, 0)
    assert proc.wait(timeout=5) == 0 and not (root / "installed").exists()


def failed_download(proc, root, marker, reason):
    win = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: (root / marker).exists())
    panel = open_panel(win)
    wait_for(lambda: any(word in label(panel, 405).lower() for word in reason))
    snapshot(panel, "updates-" + marker)
    button(panel, 2)
    wait_for(lambda: not user.IsWindow(panel))
    send(win, 0x10, 0, 0)
    assert proc.wait(timeout=5) == 0 and not (root / "installed").exists()


def bad_signature(proc, root):
    failed_download(proc, root, "signature-error", ("signature", "签名"))


def interrupted(proc, root):
    failed_download(proc, root, "network-error", ("interrupted", "未能完成下载"))


def deferred(proc, root):
    win = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(win, 101))
    with closing(listener()) as server:
        for i, value in enumerate(["127.0.0.1:" + str(server.getsockname()[1]), "desktop", "test"]):
            fill(user.GetDlgItem(win, 101 + i), value)
        send(win, 0x111, 1, 0)
        with active_desktop(server) as (peer, _):
            wait_for_desktop(win)
            # The login controls can disappear before the new session receives focus.
            wait_for(lambda: "127.0.0.1" in value_of(win))
            wait_for_keyboard(win)
            # Let the viewer finish its first resize and activation before
            # handling F12. SendMessage can re-enter that transition.
            for event in (WM_KEYDOWN, WM_KEYUP):
                assert user.PostMessageW(win, event, 0x7b, 1)
            other = wait_for(lambda: visible(proc.pid, win))
            wait_for(lambda: user.GetDlgItem(other, 101))
            time.sleep(0.2)
            panel = open_panel(other, True)
            wait_for(lambda: "99.0.0" in label(panel))
            assert not user.IsWindowEnabled(user.GetDlgItem(panel, 1))
            button(panel, 1103)
            wait_for(lambda: "Cancel update" in label(panel, 1104) or "取消更新" in label(panel, 1104))
            snapshot(panel, "updates-deferred")
            button(panel, 2)
            wait_for(lambda: not user.IsWindow(panel))
            tap(other, 556)  # Close only the new connection tab.
            wait_for(lambda: not user.IsWindow(other) and user.IsWindowVisible(win))
            assert not (root / "installed").exists()
            # The remaining window repaints the single-tab toolbar after WM_NCDESTROY.
            user.UpdateWindow(win)
            snapshot(win, "updates-still-connected")
            key(win, ord("A"))
            letter(peer, "a")
            post_button(win, "disconnect")
            wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 101)))
    assert not (root / "installed").exists()
    send(win, 0x10, 0, 0)
    assert proc.wait(timeout=5) == 0
    assert (root / "installed").read_text() == "verified"


def immediate(proc, root):
    win = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(win, 101))
    time.sleep(0.15)
    panel = open_panel(win)
    wait_for(lambda: "99.0.0" in label(panel))
    button(panel, 1)
    assert proc.wait(timeout=5) == 0
    assert (root / "installed").read_text() == "verified"


if __name__ == "__main__":
    assert Path(sys.argv[1]).name.lower() == "clipboard_fixture.exe"
    with tempfile.TemporaryDirectory() as folder:
        env = quiet_environment(folder)
        root = Path(folder) / "CorgiDesk"
        for test in (exercise, bad_signature, interrupted, deferred, immediate):
            if test == bad_signature:
                env["CORGIDESK_TEST_BAD_SIGNER"] = "1"
            elif test == interrupted:
                env.pop("CORGIDESK_TEST_BAD_SIGNER")
                env["CORGIDESK_TEST_INTERRUPTED"] = "1"
            elif test == deferred:
                env.pop("CORGIDESK_TEST_INTERRUPTED")
                (root / "preferences.ini").write_text("[Interface]\nChimes=0\nUpdates=1\n", encoding="ascii")
            elif test == immediate:
                (root / "installed").unlink()
            proc = launch_viewer(sys.argv[1], env, activate=True)
            try:
                test(proc, root)
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()
