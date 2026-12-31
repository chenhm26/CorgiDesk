"""Timing advice on a synthetic listener, with no credentials on preflight."""
from contextlib import closing
from pathlib import Path
import tempfile
import time

from apple_desktop import pushing, read, rect, update, virtual_display
from connection_ui import check_details, wait_for_check
from device_states_ui import no_checks
from devices_ui import button, click
from history_ui import endpoint, viewer
from loopback import listener
from reuse_ui import review
from ui_smoke import (WM_LBUTTONDOWN, WM_LBUTTONUP, fill, home_click, menu_items, paint_controls,
                      send, size, snapshot, user, value_of, wait_for, wait_for_desktop)


def check(win, server, delay=.22, low=True, capture="recommend-probe"):
    # Entering a valid address adds the connection test link at the next paint.
    paint_controls(win)
    # Answer immediately when testing a quick link. Do not count a dialog animation.
    scale = size(win)[0] / 840
    point = (round(151 * scale) << 16) | round(166 * scale)
    for msg in (WM_LBUTTONDOWN, WM_LBUTTONUP):
        assert user.PostMessageW(win, msg, int(msg == WM_LBUTTONDOWN), point)
    with closing(server.accept()[0]) as sock:
        sock.settimeout(3)
        time.sleep(delay)
        sock.sendall(b"RFB 003.889\n")
        assert not sock.recv(1), "A service check must send no application data"
    wait_for_check(win, "收到 Mac 屏幕共享响应", "Mac Screen Sharing responded")
    panel = check_details(win)
    wait_for(lambda: user.IsWindowEnabled(user.GetDlgItem(panel, 1)))
    text = value_of(user.GetDlgItem(panel, 402))
    expected = ("省流量", "Low bandwidth") if low else ("均衡", "Balanced")
    assert "ms" in text and any(label in text for label in expected), text
    assert "UDP" in text and "secret" not in text and "demo-user" not in text
    assert not user.IsWindowVisible(user.GetDlgItem(panel, 2)), "A successful check has one action"
    snapshot(panel, capture)
    button(panel, 1)


def verify(win, low, transport="TCP"):
    text = review(win)
    assert transport in text.splitlines()[2], text
    expected = ("省流量", "Low bandwidth") if low else ("均衡", "Balanced")
    assert any(label in text.splitlines()[2] for label in expected), text


def selection(folder, server, other):
    with viewer(folder) as win:
        menu_items(win, "language", select=509)
        address = user.GetDlgItem(win, 101)
        fill(address, endpoint(server))
        check(win, server, delay=0, low=False, capture="recommend-fast")
        assert "共享原屏 · 均衡" in review(win)
        fill(user.GetDlgItem(win, 102), "demo-user")
        fill(user.GetDlgItem(win, 103), "secret-password")
        home_click(win, "virtual_display")
        verify(win, False)
        no_checks([server], .15)
        snapshot(win, "recommend-initial")
        # The observed relay replied in 78 ms despite limited throughput.
        check(win, server, delay=.078)
        snapshot(win, "recommend-slow")
        verify(win, True)
        assert send(user.GetDlgItem(win, 103), 0x0e, 0, 0) == len("secret-password")
        home_click(win, "customize")
        home_click(win, "balanced")
        home_click(win, "performance")
        snapshot(win, "recommend-custom")
        home_click(win, "customize")
        check(win, server, capture="recommend-keep")
        verify(win, False, "UDP")
        snapshot(win, "recommend-manual")
        home_click(win, "use_auto")
        verify(win, True)
        fill(address, endpoint(other))
        verify(win, False)
        no_checks([server, other], .2)
        menu_items(win, "language", select=510)
        check(win, other, capture="recommend-probe-en")
        snapshot(win, "recommend-slow-en")
        verify(win, True)
        home_click(win, "customize")
        home_click(win, "performance")
        snapshot(win, "recommend-custom-en")
        home_click(win, "customize")
        snapshot(win, "recommend-manual-en")
        home_click(win, "use_auto")
        verify(win, True)
        # An incompatible response on retest must invalidate the old advice.
        click(win, 166, 151)
        with closing(other.accept()[0]) as sock:
            sock.settimeout(3)
            sock.sendall(b"RFB 003.008\n")
            assert not sock.recv(1)
        wait_for_check(win, "服务不兼容", "Incompatible service")
        panel = check_details(win)
        assert user.IsWindowVisible(user.GetDlgItem(panel, 2)), "A failed check still offers Back"
        button(panel, 2)
        verify(win, False)
        assert not (Path(folder) / "CorgiDesk" / "devices.dat").exists()
        assert not (Path(folder) / "CorgiDesk" / "history.txt").exists()


def direct(folder, server, manual, tested=False):
    with viewer(folder) as win:
        home_click(win, "virtual_display")
        if manual:
            home_click(win, "customize")
            home_click(win, "balanced")
        for i, text in enumerate((endpoint(server), "fixture", "test")):
            fill(user.GetDlgItem(win, 101 + i), text)
        if tested:
            check(win, server, delay=.078, capture="recommend-before-connect")
        send(win, 0x111, 1, 0)
        with closing(server.accept()[0]) as sock:
            sock.settimeout(6)
            if not tested:
                time.sleep(.078)
            preset = (1600, 900) if manual else (1280, 720)
            virtual_display(sock, "tcp_virtual", preset, lambda *_: wait_for_desktop(win),
                            interval=0 if manual else 80000)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 103)))
        paint_controls(win)  # The edit can reappear before the review button is clickable.
        # A fresh fast connection supersedes the earlier slow preflight on return.
        verify(win, not manual and not tested)
        no_checks([server], .2)


def congestion(folder, server):
    with viewer(folder) as win:
        home_click(win, "virtual_display")
        for i, text in enumerate((endpoint(server), "fixture", "test")):
            fill(user.GetDlgItem(win, 101 + i), text)
        send(win, 0x111, 1, 0)

        def busy(channel, *_):
            wait_for_desktop(win)
            for i in range(4):
                frame = update(rect(20, 20, 125, 100, 0, bytes([i]) * 50000))
                channel.send_record(frame[:1000])
                time.sleep(.080)
                channel.send_record(frame[1000:])
            push = read(channel, 16)
            delay = int.from_bytes(push[4:8], "big")
            assert delay and push == pushing(1600, 900, delay), push

        with closing(server.accept()[0]) as sock:
            sock.settimeout(6)
            virtual_display(sock, "tcp_virtual", (1600, 900), busy)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 103)))
        paint_controls(win)
        verify(win, True)
        check(win, server, delay=0, capture="recommend-busy")  # A fast greeting cannot rule out a narrow link.
        verify(win, True)


if __name__ == "__main__":
    with closing(listener()) as first, closing(listener()) as second, tempfile.TemporaryDirectory() as profile:
        selection(profile, first, second)
        direct(profile, first, False)
        direct(profile, first, True)
        direct(profile, first, False, tested=True)
        congestion(profile, first)
