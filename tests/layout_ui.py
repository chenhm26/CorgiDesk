"""Real viewer with fixture-only Windows colors and display density. No OS settings change."""
from contextlib import closing
import sys
import tempfile

from access_ui import accessible
from loopback import listener, secure_desktop
from ui_smoke import (desktop, fill, find_viewer, home_point, key, menu_items, mouse, owned_dialog,
                      paint_controls, quiet_environment, screen_point, send, size,
                      snapshot, user, wait_for, wait_for_desktop, wait_for_keyboard)
from ui_viewer import launch_viewer


def post(win, x, y):
    point = (y << 16) | x
    for message in (0x201, 0x202):
        assert user.PostMessageW(win, message, int(message == 0x201), point)


def resize(win, span, dpi):
    target = round(span * dpi)
    outer = target
    # Keep the fixture's requested layout even on a smaller test desktop.
    flags = 0x16 | 0x0400  # SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING
    for _ in range(2):
        assert user.SetWindowPos(win, None, 0, 0, outer, round(700 * dpi), flags)
        outer += target - size(win)[0]
    assert size(win)[0] == target, (span, dpi, target, size(win))
    paint_controls(win)


def check(win, server, dpi, language, theme):
    # WM_CREATE can expose the fields before Direct2D has built the header hit regions.
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 103)))
    paint_controls(win)
    wait_for(lambda: send(win, 0x84, 0, screen_point(win, *home_point(win, "settings"))) == 1)
    menu_items(win, "language", select=509 if language == "zh" else 510)
    wait_for(lambda: ("密码" in accessible(user.GetDlgItem(win, 103))[0]) == (language == "zh"))
    dark = theme in ("dark", "black")
    menu_items(win, "settings", select=502 if theme in ("light", "black") else 503)
    # The activated sign-in form keeps the address focused across menu changes.
    wait_for_keyboard(user.GetDlgItem(win, 101))
    paint_controls(win)
    colors = dict(black="000000", white="ffffff", dark="1e1c1c", light="ffffff")
    expected = bytes.fromhex(colors[theme])
    tag = f"{language}-{theme}-{round(dpi * 100)}"
    home = snapshot(win, "form-" + tag)
    assert home(10, 10) == expected, (tag, home(10, 10))
    if theme in ("black", "white"):
        x = size(win)[0] / 840
        y = size(win)[1] - round(x * 40)
        # Primary buttons use system highlight and selected text, never hard-coded white.
        assert home(round(x * 614), y) == bytes.fromhex("ffff00" if dark else "650d41")
    mouse(win, *home_point(win, "address"))
    wait_for_keyboard(user.GetDlgItem(win, 101))
    for edit in (102, 103):
        key(win, 0x09)
        wait_for_keyboard(user.GetDlgItem(win, edit))
    for _ in range(2):  # Reveal, then username help.
        key(win, 0x09)
    paint_controls(win)
    name, role, state = accessible(win)
    assert ("短用户名" in name or "short name" in name) and state & 0x400, (tag, name, state)
    key(win, 0x20)
    paint_controls(win)
    assert accessible(win)[2] & 0x200
    snapshot(win, tag + "-name-help")
    key(win, 0x1b)
    for _ in range(2):  # Remember address, then screen mode.
        for message in (0x100, 0x101):
            assert user.PostMessageW(win, message, 0x09, 1)
    wait_for_keyboard(win)
    wait_for(lambda: accessible(win)[1] == 0x2d)
    shared = "共享原屏" if language == "zh" else "Share Mac screen"
    virtual = "虚拟屏幕" if language == "zh" else "Virtual display"
    for action, choice in ((None, shared), (0x27, virtual), (0x09, "TCP"), (0x27, "UDP")):
        if choice == "TCP":
            key(win, 0x09)
            paint_controls(win)
            label, role, state = accessible(win)
            assert ("自定义" in label or "Customize" in label) and role == 0x2b, (tag, label, role)
            assert state & 0x400, (tag, "collapsed", state)
            key(win, 0x20)
            paint_controls(win)
            assert accessible(win)[2] & 0x200, (tag, "expanded")
        if action:
            key(win, action)
        paint_controls(win)
        label, role, state = accessible(win)
        assert role == 0x2d and state & 16 and choice in label, (tag, label, role, state)
    mouse(win, *home_point(win, "address"))
    wait_for_keyboard(user.GetDlgItem(win, 101))
    for _ in range(6):
        key(win, 0x09)
    wait_for_keyboard(win)
    paint_controls(win)
    assert virtual in accessible(win)[0]
    key(win, 0x25)
    paint_controls(win)
    assert shared in accessible(win)[0]
    key(win, 0x09)  # Collapse button
    key(win, 0x09)  # The hidden transport group is skipped.
    key(win, 0x27)
    paint_controls(win)
    label, role, state = accessible(win)
    assert label == ("省流量" if language == "zh" else "Low bandwidth"), (tag, label)
    assert role == 0x2d and state & 16, (tag, role, state)  # Checked radio button
    key(win, 0x25)
    for i, value in enumerate([f"127.0.0.1:{server.getsockname()[1]}", "desktop", "test-secret"]):
        fill(user.GetDlgItem(win, 101 + i), value)
    send(win, 0x111, 1, 0)
    with closing(server.accept()[0]) as sock:
        peer = secure_desktop(sock, "mac", 3840, 2160, commands={31, 33}, clipboard=True,
                              username=b"desktop", password=b"test-secret")
        peer.sendall(desktop())
        wait_for_desktop(win)
        wait_for_keyboard(win)
        # Test the longest disconnect label without invoking any remote command.
        resize(win, 1180, dpi)
        post(win, size(win)[0] - round(160 * dpi), round(27 * dpi))
        menu_items(win, "leave", select=3, already_open=True)
        wait_for_keyboard(win)
        for span in (680, 719, 720, 939, 940, 1179, 1180):
            resize(win, span, dpi)
            width, height = size(win)
            compact = span < 940
            button = 34 if compact else 40 if span < 1180 else 44
            y = round((22 if compact else 27) * dpi)
            for i, code in enumerate((20, 9, 8)):
                x = width - round((i + 0.5) * button * dpi)
                assert send(win, 0x84, 0, screen_point(win, x, y)) == code, (tag, span, code)
            if span not in (680, 940, 1180):
                continue
            y = round((71 if compact else 27) * dpi)
            # Ask-to-lock uses the wider disconnect button. The right-hand
            # chevron still opens sharing settings next to the text switch.
            settings_x = {680: 210, 940: 264, 1180: 306}[span]
            post(win, round(settings_x * dpi), round((71 if compact else 38) * dpi))
            dialog = owned_dialog(win, 211)
            assert not send(user.GetDlgItem(dialog, 211), 0xf0, 0, 0)
            send(user.GetDlgItem(dialog, 2), 0xf5, 0, 0)
            wait_for_keyboard(win)
            x = width - round(((10 if compact else 3 * button + 12) + 208) * dpi)
            mouse(win, x, y)
            paint_controls(win)
            # A reduced-motion/high-contrast panel must be in place on the first paint.
            # Otherwise wait until its left edge reaches the final position.
            if theme in ("light", "dark"):
                panel_width = round(max(300, min(span * .28, 380)) * dpi)
                wait_for(lambda: snapshot(win, None)(width - panel_width + round(5 * dpi), height // 2) == expected)
            frame = snapshot(win, f"panel-{tag}-{span}")
            assert frame(width - round(7 * dpi), height - round(24 * dpi)) == expected, (tag, span)
            assert frame(round(130 * dpi), height // 2) == bytes.fromhex("ce6430"), "Remote pixels must not be recolored"
            if span == 680 and language == "en":
                # The long lock-on-leave notice must extend above the standard one-line region.
                band = {frame(round(i * dpi), height - round(j * dpi))
                        for i in range(30, 344, 2) for j in range(69, 86)}
                assert len(band) > 4, (tag, "Lock warning must wrap above the last line")
            mouse(win, x, y)
            paint_controls(win)


if __name__ == "__main__":
    for density, language, theme in ((100, "en", "black"), (125, "zh", "white"), (150, "en", "light"),
                                     (200, "zh", "dark"), (125, "en", "dark"), (100, "zh", "light")):
        print(f"Testing {density}%, {language}, {theme}", flush=True)
        with closing(listener()) as server, tempfile.TemporaryDirectory() as tmp:
            env = dict(quiet_environment(tmp), CORGIDESK_TEST_COLOR=theme, CORGIDESK_TEST_DPI=str(density * 96 // 100))
            proc = launch_viewer(sys.argv[1], env, activate=True)
            try:
                check(wait_for(lambda: find_viewer(proc.pid)), server, density / 100, language, theme)
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()
    print("Window caption, sharing, remote colors and toolbar verified at 100–200% in English and Chinese")
