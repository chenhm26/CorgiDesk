"""High performance, explicit fallback and display selection with synthetic Mac peers."""
from contextlib import closing
from struct import pack
import select
import socket
import sys
import tempfile
import time

from ui_viewer import launch_viewer
from apple_desktop import display_layout, virtual_display
from apple_media import exercise
from loopback import events, read, secure_desktop, update
from ui_smoke import (check_disabled, fill, find_viewer, home_click, key, lossless, menu_items, mouse, owned_dialog,
                      quiet_environment, screen_point, send, size, snapshot, user, value_of, wait_for, wait_for_desktop)


def check_audio_details(window, muted, *, require_software=True):
    # Inspect immediately, before the next one-second toolbar refresh.
    scale = user.GetDpiForWindow(window) / 96
    point = (round(38 * scale) << 16) | round(110 * scale)
    for message in (0x201, 0x202):
        assert user.PostMessageW(window, message, int(message == 0x201), point)
    dialog = owned_dialog(window, 701)
    try:
        summary = value_of(user.GetDlgItem(dialog, 402))
        assert "Apple H.264" in summary or "Apple HEVC" in summary, summary
        assert "TCP RTT" in summary and "RTP" in summary, summary
        assert "乱序等待上限 12 ms" in summary or "Reorder limit 12 ms" in summary, summary
        assert any("RTP" in line for line in summary.splitlines()[:8]), summary
        assert "解码" in summary or "Decode" in summary, summary
        if require_software and "Apple H.264" in summary:
            assert "软件解码" in summary or "Software decode" in summary, summary
            assert "D3D11" not in summary, summary
        assert "绘制" in summary or "render" in summary, summary
        if muted or "AUDIO_UNAVAILABLE" in summary:
            assert "+ AAC" not in summary, summary
        return summary
    finally:
        send(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))


def check_displays(window, peer):
    # The third entry mirrors a display. Only the two independent screens are selectable.
    colors = [bytes.fromhex("c8602000"), bytes.fromhex("16894000")]

    def show(selected, screens, monitors=2):
        tiles = [lossless(i * 1920, 0, 1920, 1080, colors[screen] * (1920 * 1080))
                 for i, screen in enumerate(screens)]
        peer.sendall(update(display_layout(selected, len(tiles) * 1920, 1080, monitors=monitors), *tiles))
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
    def switch(choice, screen, visible):
        choose(choice, screen)
        show(screen or 0xffffffff, visible)
        assert menu_items(window, "displays", checked=True) & {20, 21, 22} == {choice}

    def click_position():
        width, height = size(window)
        mouse(window, width // 2, height // 2)
        received = events(peer)
        down = next(e for e in received if e[:2] == ("pointer", 1))
        assert next(e for e in received if e[0] == "pointer")[1] == 0
        return down[2:]

    switch(22, 42, [1])
    assert 41 in menu_items(window, "zoom", checked=True)
    w, h = size(window)
    pos = screen_point(window, w // 2, h // 2)
    send(window, 0x20a, ((120 * 8) << 16) | 8, pos)  # Ctrl+wheel
    send(window, 0x207, 16, (h // 2 << 16) | (w // 2))
    for msg, flags in ((0x200, 16), (0x208, 0)):
        send(window, msg, flags, ((h // 2 + 72) << 16) | (w // 2 + 180))
    before = click_position()
    assert before[0] < 950, before
    switch(21, 14, [0])
    assert 41 in menu_items(window, "zoom", checked=True)
    key(window, 0x78)  # F9 sets actual size on the first display only.
    switch(22, 42, [1])
    assert not menu_items(window, "zoom", checked=True)
    assert click_position() == before, "Returning to the same screen changed the remote click"
    key(window, 0x77)  # F8 fits the current display.
    switch(21, 14, [0])
    assert 42 in menu_items(window, "zoom", checked=True)
    switch(22, 42, [1])
    assert 41 in menu_items(window, "zoom", checked=True)
    switch(20, 0, [0, 1])
    assert 41 in menu_items(window, "zoom", checked=True)
    # Removing a screen invalidates saved views, even with the same remaining ID.
    show(14, [1], monitors=1)
    assert 41 in menu_items(window, "zoom", checked=True)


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
            assert "UDP" in heading and "TCP" in heading, heading
            assert "源端口" in summary or "source ports" in summary, summary
    finally:
        send(user.GetDlgItem(dialog, 1), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(dialog))
    tcp = mode == "media_no_udp"
    mouse(window, round((463 if tcp else 272) * scale), round(527 * scale))
    assert not send(password, 0x0e, 0, 0)
    assert value_of(user.GetDlgItem(window, 102)) == "fixture"
    assert not select.select([server], [], [], 0.3)[0], "Switching mode must not log in"
    fill(password, "test")
    send(window, 0x111, 1, 0)
    with closing(server.accept()[0]) as sock:
        if tcp:
            def displayed(*args):
                wait_for_desktop(window)
                assert 15 in menu_items(window, "resolution", checked=True)
            virtual_display(sock, "tcp_virtual", (1600, 900), displayed)
            return
        # Capability negotiation is independent of the user's sharing permission.
        peer = secure_desktop(sock, "mac", 3840, 1080, commands={13, 31, 33, 34},
                              username=b"fixture", clipboard=True)
        check_displays(window, peer)
    wait_for(lambda: user.IsWindowVisible(password))


def check(proc, server):
    window = wait_for(lambda: find_viewer(proc.pid))
    wait_for(lambda: user.GetDlgItem(window, 101))
    time.sleep(.15)
    assert 516 in menu_items(window, "settings", checked=True)
    menu_items(window, "settings", select=516)
    home_click(window, "virtual_display")
    home_click(window, "customize")
    home_click(window, "performance")
    time.sleep(0.1)
    snapshot(window, "media-home")
    fill(user.GetDlgItem(window, 101), "127.0.0.2:" + str(server.getsockname()[1]))
    fill(user.GetDlgItem(window, 102), "fixture")
    fill(user.GetDlgItem(window, 103), "test")
    send(window, 0x111, 1, 0)

    def displayed(rfb, silence):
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
        # Re-enable hardware for future sessions. This connection must stay on software.
        assert 516 not in menu_items(window, "app", checked=True)
        menu_items(window, "app", select=516)
        assert 516 in menu_items(window, "app", checked=True)
        menu_items(window, "session_help", select=515)
        help_panel = owned_dialog(window, 1211)
        status = value_of(user.GetDlgItem(help_panel, 402))
        assert ("静音" in status or "muted" in status) and ("高性能" in status or "High Performance" in status)
        send(user.GetDlgItem(help_panel, 1), 0xf5, 0, 0)
        wait_for(lambda: not user.IsWindow(help_panel))
        for index, muted in enumerate((False, True), 2):
            menu_items(window, "audio", select=4 if muted else 5)
            silence(index)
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
    home_click(window, "virtual_display")
    home_click(window, "performance")
    check_fallback(window, server, "media_no_udp", "MEDIA_NO_UDP")
    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 101)))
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
