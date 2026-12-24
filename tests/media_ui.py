"""High performance, explicit fallback and display selection with synthetic Mac peers."""
from contextlib import closing
from struct import pack
import select
import socket
import sys
import tempfile
import time

from ui_viewer import launch_viewer
from apple_desktop import display_layout
from apple_media import exercise
from loopback import read, secure_desktop, update
from ui_smoke import (check_disabled, fill, find_viewer, home_click, lossless, menu_items, mouse, owned_dialog,
                      quiet_environment, send, size, snapshot, user, value_of, wait_for, wait_for_desktop)


def check_audio_details(window, muted):
    # Inspect immediately, before the next one-second toolbar refresh.
    scale = user.GetDpiForWindow(window) / 96
    point = (round(38 * scale) << 16) | round(110 * scale)
    for message in (0x201, 0x202):
        assert user.PostMessageW(window, message, int(message == 0x201), point)
    dialog = owned_dialog(window, 701)
    try:
        summary = value_of(user.GetDlgItem(dialog, 402))
        assert "Apple H.264" in summary or "Apple HEVC" in summary, summary
        if muted or "AUDIO_UNAVAILABLE" in summary:
            assert "+ AAC" not in summary, summary
    finally:
        send(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))


def check_displays(window, peer):
    # The third entry mirrors a display. Only the two independent screens are selectable.
    colors = [bytes.fromhex("c8602000"), bytes.fromhex("16894000")]

    def show(selected, screens):
        tiles = [lossless(i * 1920, 0, 1920, 1080, colors[screen] * (1920 * 1080))
                 for i, screen in enumerate(screens)]
        peer.sendall(update(display_layout(selected, len(tiles) * 1920, 1080), *tiles))
        wait_for_desktop(window)

        def rendered():
            width, height = size(window)
            pixel = snapshot(window, "display-" + str(selected))
            return all(pixel(width * x // 8, height // 2) == colors[screen][:3]
                       for x, screen in ((3, screens[0]), (5, screens[-1])))

        wait_for(rendered)

    def choose(item, command):
        menu_items(window, "displays", select=item)
        deadline = time.monotonic() + 6
        while time.monotonic() < deadline:
            kind = read(peer, 1)[0]
            if kind == 3:
                read(peer, 9)  # Frame request
            elif kind == 5:
                assert not read(peer, 5)[0]  # Pointer movement, no click
            else:
                assert kind == 13, f"Expected a display selection, got command {kind}"
                assert read(peer, 7) == pack(">BxxI", command == 0, command)
                return
        raise TimeoutError("Missing display selection")

    show(0xffffffff, [0, 1])
    items = menu_items(window, "displays")
    assert {20, 21, 22} <= items and 23 not in items
    assert {4, 5}.isdisjoint(items)
    check_disabled(window, "text")  # No inherited clipboard grant.
    assert not user.GetWindowLongW(window, -20) & 0x10, "File drops require a fresh grant"
    assert 20 in menu_items(window, "displays", checked=True)
    for choice, screen, visible in ((22, 42, [1]), (21, 14, [0]), (20, 0, [0, 1])):
        choose(choice, screen)
        show(screen or 0xffffffff, visible)
        assert menu_items(window, "displays", checked=True) & {20, 21, 22} == {choice}


def check_fallback(window, server, mode, code):
    password = user.GetDlgItem(window, 103)
    fill(password, "test")
    send(window, 0x111, 1, 0)
    with closing(server.accept()[0]) as peer:
        exercise(peer, mode)
    wait_for(lambda: user.IsWindowVisible(password) and user.IsWindowEnabled(password))
    assert not send(password, 0x0e, 0, 0)
    user.UpdateWindow(window)
    scale = size(window)[0] / 840
    point = (round(527 * scale) << 16) | round(126 * scale)
    for message in (0x201, 0x202):
        assert user.PostMessageW(window, message, int(message == 0x201), point)
    dialog = owned_dialog(window, 701)
    try:
        summary = value_of(user.GetDlgItem(dialog, 402))
        assert summary.splitlines()[1].split()[-1] == code, summary
        if mode == "media_no_udp":
            heading = value_of(user.GetDlgItem(dialog, 401))
            assert "UDP" in heading and ("标准模式" in heading or "Standard" in heading), heading
    finally:
        send(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))
    mouse(window, round(272 * scale), round(527 * scale))  # Use standard mode
    assert not select.select([server], [], [], 0.3)[0], "Switching mode must not log in"
    fill(password, "test")
    send(window, 0x111, 1, 0)
    with closing(server.accept()[0]) as sock:
        # Capability negotiation is independent of the user's sharing permission.
        peer = secure_desktop(sock, "mac", 3840, 1080, commands={13, 31, 33, 34},
                              username=b"fixture", clipboard=True)
        check_displays(window, peer)
    wait_for(lambda: user.IsWindowVisible(password))


def check(proc, server):
    window = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(window, 101))
    time.sleep(.15)
    home_click(window, "performance")
    time.sleep(0.1)
    snapshot(window, "media-home")
    fill(user.GetDlgItem(window, 101), "127.0.0.2:" + str(server.getsockname()[1]))
    fill(user.GetDlgItem(window, 102), "fixture")
    fill(user.GetDlgItem(window, 103), "test")
    send(window, 0x111, 1, 0)

    def displayed(rfb):
        wait_for_desktop(window)
        time.sleep(1.2)
        w, h = size(window)
        frame = snapshot(window, "media-viewer")
        b, g, r = frame(w // 2, h // 2)
        dpi = user.GetDpiForWindow(window) / 96
        hint = {frame(w // 2 + i, h - round(j * dpi)) for j in range(40, 52) for i in range(-55, 55)}
        assert len(hint) > 6, "The initial mute notice should identify where to turn on audio"
        assert r > 200 and b < 40 and g < 40, (b, g, r)
        assert {4, 5} <= menu_items(window, "audio") and not {1, 2, 8, 9} & menu_items(window, "audio")
        assert 4 in menu_items(window, "audio", checked=True), "New sessions start muted"
        check_audio_details(window, True)
        menu_items(window, "session_help", select=515)
        help_panel = owned_dialog(window, 1211)
        status = value_of(user.GetDlgItem(help_panel, 402))
        assert ("静音" in status or "muted" in status) and ("高性能" in status or "High Performance" in status)
        send(user.GetDlgItem(help_panel, 1), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(help_panel))
        for muted in (False, True):
            menu_items(window, "audio", select=4 if muted else 5)
            check_audio_details(window, muted)
            assert (4 in menu_items(window, "audio", checked=True)) == muted
        # An active UDP picture still carries keyboard input on the encrypted
        # control channel. No clipboard permission was granted on this connection.
        assert 9 in menu_items(window, "ime", checked=True)
        menu_items(window, "ime", select=8)
        assert 8 in menu_items(window, "ime", checked=True)
        send(window, 0x10d, 0, 0)  # WM_IME_STARTCOMPOSITION
        for candidate in (0x20, 0x31, 0x0d):
            send(window, 0x100, candidate, 1)
            send(window, 0x101, candidate, 1)
        for char in "中文":
            send(window, 0x286, ord(char), 1)
        send(window, 0x10e, 0, 0)
        menu_items(window, "ime", select=9)
        send(window, 0x10d, 0, 0)
        send(window, 0x286, ord("错"), 1)
        send(window, 0x10e, 0, 0)
        send(window, 0x100, 0x25, 1)
        send(window, 0x101, 0x25, 1)
        expected = b"".join(pack(">BBxxI", 4, down, sym)
                            for sym in (0x01004e2d, 0x01006587, 0xff51) for down in (1, 0))
        actual = read(rfb, len(expected))
        assert actual == expected, actual.hex()

    with closing(server.accept()[0]) as peer:
        exercise(peer, "media", displayed)
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 101)))
    home_click(window, "clipboard")
    check_fallback(window, server, "media_refused", "MEDIA")
    home_click(window, "performance")
    check_fallback(window, server, "media_no_udp", "MEDIA_NO_UDP")
    send(window, 0x10, 0, 0)
    assert proc.wait(timeout=4) == 0


def release_profile(profile):
    # WebView2 may still hold its lockfile or recreate files while exiting.
    try:
        profile.cleanup()
    except OSError as error:
        if isinstance(error, PermissionError) or getattr(error, "winerror", None) == 145:
            return False  # ERROR_DIR_NOT_EMPTY. The caller bounds the wait.
        raise
    return True


if __name__ == "__main__":
    profile = tempfile.TemporaryDirectory()
    with closing(socket.socket()) as server:
        server.bind(("127.0.0.2", 0))
        server.listen(1)
        server.settimeout(8)
        proc = launch_viewer(sys.argv[1], quiet_environment(profile.name), activate=True)
        try:
            check(proc, server)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
            wait_for(lambda: release_profile(profile))
