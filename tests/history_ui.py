"""Exercise history in an isolated user folder with private loopback servers."""
from contextlib import closing, contextmanager
import ctypes as c
from ctypes import wintypes as w
from pathlib import Path
import sys
import tempfile
import time

from ui_viewer import launch_viewer
from loopback import handshake, listener, secure_desktop
from ui_smoke import (check_dialog, check_grouped_fields, desktop, fill, find_viewer, home_click, home_point, key,
                      menu_items, owned_dialog, quiet_environment, send, snapshot, user, value_of, wait_for,
                      WM_LBUTTONDOWN, WM_LBUTTONUP)


class Blob(c.Structure):
    _fields_ = [("length", w.DWORD), ("data", c.c_void_p)]


def records(path):
    """Verify the actual viewer output independently, using the Windows user's DPAPI key."""
    if not path.exists():
        return []
    data = path.read_bytes()
    assert data and b"\x31\x00\x32\x00\x37\x00\x2e\x00" not in data
    buffer = c.create_string_buffer(data)
    encrypted, plain = Blob(len(data), c.addressof(buffer)), Blob()
    assert c.windll.crypt32.CryptUnprotectData(c.byref(encrypted), None, None, None, None, 1,
                                              c.byref(plain))
    try:
        lines = c.string_at(plain.data, plain.length).decode("utf-16-le").splitlines()
    finally:
        c.windll.kernel32.LocalFree(c.c_void_p(plain.data))
    assert lines.pop(0) == "FrameFit/1"
    assert all("fixture-secret" not in line and line.partition("\t")[0].isdigit() for line in lines)
    return [line.split("\t", 1)[1] for line in lines]


@contextmanager
def viewer(folder, upgrade=None, keep_center=False):
    proc = launch_viewer(sys.argv[1], quiet_environment(folder))
    try:
        window = wait_for(lambda: find_viewer(proc.pid))
        wait_for(lambda: user.GetDlgItem(window, 101))
        if upgrade:
            dialog = owned_dialog(window, 501)
            check_dialog(window, dialog, action=6)
            assert value_of(dialog) in ("未加密的连接记录", "Unencrypted history")
            assert send(dialog, 0x400, 0, 0) & 0xffff == 2  # DM_GETDEFID: decide later
            snapshot(dialog, "legacy")
            send(user.GetDlgItem(dialog, upgrade), 0xf5, 0, 0)
            wait_for(lambda: user.IsWindowEnabled(window))
        time.sleep(0.15)
        if not keep_center and user.IsWindowVisible(user.GetDlgItem(window, 200)):
            key(window, 0x1b)  # Leave the new home page before testing the original form.
            wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(window, 101)))
        yield window
        send(window, 0x10, 0, 0)
        assert proc.wait(timeout=4) == 0
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()


def click(window, control):
    home_click(window, control)
    time.sleep(0.1)


def endpoint(server):
    # Windows can assign 5900 to our listener. History omits the default port.
    host, port = server.getsockname()
    return host if port == 5900 else f"{host}:{port}"


def login(window, server, ok=True, mode="denied"):
    password = user.GetDlgItem(window, 103)
    assert value_of(user.GetDlgItem(window, 101)) == endpoint(server)
    username = value_of(user.GetDlgItem(window, 102)).encode()
    fill(password, "fixture-secret")
    send(window, 0x111, 1, 0)
    with closing(server.accept()[0]) as peer:
        if ok:
            channel = secure_desktop(peer, "mac", 3840, 2160, username=username, password=b"fixture-secret")
            channel.sendall(desktop())
            wait_for(lambda: not user.IsWindowVisible(password))
        else:
            assert not handshake(peer, mode, 3840, 2160)
    wait_for(lambda: user.IsWindowVisible(password) and user.IsWindowEnabled(password))
    time.sleep(0.1)
    assert send(password, 0x0e, 0, 0) == 0  # WM_GETTEXTLENGTH


def connect(window, server, ok, remember=False):
    fill(user.GetDlgItem(window, 101), endpoint(server))
    fill(user.GetDlgItem(window, 102), "desktop")
    if remember:
        click(window, "save_address")
    login(window, server, ok)
    return endpoint(server)


def dialog_click(window, control):
    x, y = home_point(window, control)
    point = (y << 16) | x
    user.PostMessageW(window, WM_LBUTTONDOWN, 1, point)
    user.PostMessageW(window, WM_LBUTTONUP, 0, point)


def setup_guide(window, language):
    fields = [user.GetDlgItem(window, i) for i in (101, 102, 103)]
    original = [value_of(field) for field in fields]
    dialog_click(window, "guide")
    dialog = owned_dialog(window, 601)
    check_dialog(window, dialog, cancel=602)
    back = user.GetDlgItem(dialog, 602)
    action = user.GetDlgItem(dialog, 1)
    instructions = user.GetDlgItem(dialog, 601)
    assert not user.IsWindowEnabled(back)
    words = ["系统设置", "仅这些用户", "whoami", "连接到 Mac"] if language == "zh" else [
        "System Settings", "Only these users", "whoami", "Connect to Mac"]
    for page, word in enumerate(words):
        wait_for(lambda: word in value_of(instructions))
        assert bool(user.IsWindowEnabled(back)) == (page > 0)
        if page == 1:
            send(back, 0xf5, 0, 0)
            assert words[0] in value_of(instructions)
            send(action, 0xf5, 0, 0)
            assert word in value_of(instructions)
        time.sleep(0.23)
        snapshot(dialog, f"setup-{language}-{page + 1}")
        send(action, 0xf5, 0, 0)
    wait_for(lambda: not user.IsWindow(dialog))
    assert user.IsWindowEnabled(window) and original == [value_of(field) for field in fields]
    dialog_click(window, "guide")
    dialog = owned_dialog(window, 601)
    assert words[0] in value_of(user.GetDlgItem(dialog, 601))
    send(user.GetDlgItem(dialog, 8), 0xf5, 0, 0)
    wait_for(lambda: not user.IsWindow(dialog))


def privacy(window):
    dialog_click(window, "privacy")

    dialog = owned_dialog(window, 301)
    check_dialog(window, dialog, cancel=None)
    body = user.GetDlgItem(dialog, 301)
    text = value_of(body).replace("\r\n", "\n")
    assert text.startswith("CorgiDesk ")
    assert "DPAPI" in text and "90" in text
    assert not user.IsWindowVisible(user.GetDlgItem(dialog, 302))
    language = "zh" if "隐私说明" in text else "en"
    document = "PRIVACY.md" if language == "zh" else "PRIVACY.en.md"
    assert text == (Path(__file__).resolve().parents[1] / document).read_text(encoding="utf-8")
    time.sleep(0.55)
    notice = snapshot(dialog, "privacy-" + language)
    assert notice(8, 8) == snapshot(window, "parent-" + language)(8, 8)
    assert send(body, 0xBA, 0, 0) > 10  # EM_GETLINECOUNT
    send(body, 0x115, 7, 0)  # WM_VSCROLL, SB_BOTTOM
    send(body, 0x115, 8, 0)  # SB_ENDSCROLL
    assert send(body, 0xCE, 0, 0) > 0  # EM_GETFIRSTVISIBLELINE
    snapshot(dialog, "privacy-end-" + language)
    send(user.GetDlgItem(dialog, 1 if language == "zh" else 8), 0xf5, 0, 0)
    wait_for(lambda: not user.IsWindow(dialog))
    wait_for(lambda: user.IsWindowEnabled(window))
    return language


def about(window, language):
    dialog_click(window, "about")
    dialog = owned_dialog(window, 301)
    check_dialog(window, dialog, cancel=302)
    assert value_of(dialog) == ("关于 CorgiDesk" if language == "zh" else "About CorgiDesk")
    content = value_of(user.GetDlgItem(dialog, 301))
    assert ("GitHub 项目主页" if language == "zh" else "GitHub project") in content
    assert "本地开发预览版" not in content and "Local development preview" not in content
    version = (Path(__file__).resolve().parents[1] / "VERSION").read_text(encoding="ascii").strip()
    for item in ("CorgiDesk v" + version, "GPL-2.0-or-later", "Media Foundation", "WebView2", "THIRD_PARTY.md",
                 "Copyright", "GitHub", "https://github.com/chenhm26/CorgiDesk", "SECURITY.md"):
        assert item in content, item
    time.sleep(0.35)
    snapshot(dialog, "about-" + language)
    button = user.GetDlgItem(dialog, 302)
    assert user.IsWindowVisible(button)
    assert value_of(button) == ("许可全文" if language == "zh" else "Licenses")
    send(button, 0xf5, 0, 0)
    body = user.GetDlgItem(dialog, 301)
    licenses = value_of(body).replace("\r\n", "\n")
    for item in ("Microsoft WebView2 Loader", "Redistributions in binary form", "THE POSSIBILITY OF SUCH DAMAGE",
                 "Jean-loup Gailly", "Andrew Chen", "mingw-w64 project", "GNU GENERAL PUBLIC LICENSE",
                 "Public License instead of this License."):
        assert item in licenses, item
    assert value_of(button) == ("返回简介" if language == "zh" else "Back")
    snapshot(dialog, "licenses-" + language)
    send(body, 0x115, 7, 0)  # scroll to the last license
    assert send(body, 0xCE, 0, 0) > 0
    send(button, 0xf5, 0, 0)
    assert value_of(body) == content
    assert send(body, 0xCE, 0, 0) == 0
    send(dialog, 0x111, 2, 0)  # IDCANCEL, also sent by Escape
    wait_for(lambda: not user.IsWindow(dialog))
    wait_for(lambda: user.IsWindowEnabled(window))


def clear(window, accept):
    dialog_click(window, "clear")

    dialog = owned_dialog(window, 6)
    check_dialog(window, dialog, action=6, cancel=7)
    assert send(dialog, 0x400, 0, 0) & 0xffff == 7  # Default must not delete
    snapshot(dialog, "clear-history")
    send(user.GetDlgItem(dialog, 6 if accept else 7), 0xf5, 0, 0)
    wait_for(lambda: user.IsWindowEnabled(window))
    time.sleep(0.1)


def pressed_language(window, name):
    x, y = home_point(window, "language")
    send(window, WM_LBUTTONDOWN, 1, (y << 16) | x)
    try:
        time.sleep(0.25)
        pixel = snapshot(window, name)
        # Only compare the glyph region while the button has the same pressed color.
        return b"".join(pixel(i, j) for i in range(x - y // 3, x + y // 3)
                        for j in range(y - y // 3, y + y // 3))
    finally:
        send(window, WM_LBUTTONUP, 0, 0)  # Release outside the button to cancel.


def preferences(folder):
    path = Path(folder) / "CorgiDesk" / "preferences.ini"
    path.parent.mkdir()
    path.write_text("[Interface]\nMotion=1\nChimes=0\nTheme=1\n", encoding="ascii")
    with viewer(folder) as win:
        assert menu_items(win, "motion", checked=True) == {2}
        assert menu_items(win, "theme", checked=True) == {2}
        assert snapshot(win, "light-start")(8, 8)[2] > 225
        animated = pressed_language(win, "press-animated")
        click(win, "motion")
        assert menu_items(win, "motion", checked=True) == {3}
        assert animated != pressed_language(win, "press-static")
        click(win, "motion")
        click(win, "theme")
        click(win, "chime")
        assert "Chimes=1" in path.read_text(encoding="ascii")
    with viewer(folder) as win:
        assert menu_items(win, "motion", checked=True) == {2}
        assert menu_items(win, "theme", checked=True) == {3}
        assert snapshot(win, "dark-start")(8, 8)[2] < 100
        click(win, "chime")
        assert "Chimes=0" in path.read_text(encoding="ascii")
    assert not (path.parent / "history.txt").exists()


def accounts(folder, one, two):
    path = Path(folder) / "CorgiDesk" / "history.txt"
    first, second = endpoint(one), endpoint(two)
    with viewer(folder) as win:
        address, username = user.GetDlgItem(win, 101), user.GetDlgItem(win, 102)
        fill(address, first)
        fill(username, "alice")
        click(win, "save_address")  # Remember address
        click(win, "save_username")  # Remember username
        login(win, one, False)
        assert not path.exists()
        login(win, one, False, "no_encryption")
        assert not path.exists()
        login(win, one)
        assert records(path) == [first + "\talice"]
        fill(address, second)
        assert not value_of(username)
        fill(username, "bob")
        click(win, "save_address")
        click(win, "save_username")
        login(win, two)

    saved = [second + "\tbob", first + "\talice"]
    assert records(path) == saved
    with viewer(folder) as win:
        address, username, password = (user.GetDlgItem(win, i) for i in (101, 102, 103))
        assert value_of(address) == second and value_of(username) == "bob"
        assert send(password, 0x0e, 0, 0) == 0
        click(win, "language")  # Switch language
        assert user.IsWindowVisible(username) and value_of(username) == "bob"
        click(win, "reveal")  # Show password
        fill(password, "unused")
        assert send(password, 0xd2, 0, 0) == 0  # EM_GETPASSWORDCHAR
        fill(address, first)
        assert value_of(username) == "alice"
        assert send(password, 0x0e, 0, 0) == 0 and send(password, 0xd2, 0, 0) != 0
        fill(address, "new-mac.local")
        assert not value_of(username)
        click(win, "recent")
        click(win, "first")
        assert value_of(username) == "bob"
        fill(username, "wrong")
        login(win, two, False)
        assert records(path) == saved
        click(win, "recent")
        key(win, 0x0d)  # Reselect the same address to recover the saved username
        assert value_of(username) == "bob"
        login(win, two)  # Only enter a password
        assert records(path) == saved
        click(win, "save_username")  # Uncheck without reconnecting.
        assert records(path) == [second, first + "\talice"]
        assert value_of(username) == "bob"  # Still usable in this form.
        login(win, two, False)
        assert records(path) == [second, first + "\talice"]

    with viewer(folder) as win:
        username = user.GetDlgItem(win, 102)
        assert not value_of(username)
        click(win, "recent")
        click(win, "second")
        assert value_of(username) == "alice"
        click(win, "recent")
        click(win, "remove_second")
        assert not value_of(username)
        assert records(path) == [second]
        clear(win, True)
        assert not path.exists()

    with viewer(folder) as win:
        fill(user.GetDlgItem(win, 101), first)
        fill(user.GetDlgItem(win, 102), "alice")
        click(win, "save_address")
        click(win, "save_username")
        login(win, one)
        assert records(path) == [first + "\talice"]
        click(win, "save_address")  # Forget both immediately.
        assert not path.exists()
        login(win, one)
        assert not path.exists()
    with viewer(folder) as win:
        assert not value_of(user.GetDlgItem(win, 101))
        assert not value_of(user.GetDlgItem(win, 102))


def exercise(folder):
    # Keep using the same profile directory, including after Clear all.
    path = Path(folder) / "FrameFit" / "history.txt"
    path.parent.mkdir()
    with viewer(folder) as win, closing(listener()) as server, closing(listener()) as other:
        assert value_of(user.GetDlgItem(win, 101)) == ""
        connect(win, server, False)
        assert not path.exists()
        connect(win, server, True)
        assert not path.exists(), "Address history must be opt-in even after successful login"
        click(win, "save_username")  # Username cannot silently opt into address storage.
        login(win, server)
        assert not path.exists()
        first = connect(win, server, True, remember=True)
        assert records(path) == [first]
        second = connect(win, other, True, remember=True)
        connect(win, server, True)
        assert records(path) == [first, second]

    with viewer(folder) as win:
        address, password = user.GetDlgItem(win, 101), user.GetDlgItem(win, 103)
        assert value_of(address) == first and value_of(password) == ""
        fill(password, "unused")
        click(win, "reveal")
        assert send(password, 0xd2, 0, 0) == 0
        click(win, "recent")
        assert user.IsWindowVisible(password), "The history panel should leave the form visible"
        assert send(password, 0xd2, 0, 0), "Opening history must mask a revealed password"
        assert value_of(address) == first
        click(win, "second")  # second row
        assert value_of(address) == second and value_of(password) == ""
        assert user.IsWindowVisible(password)
        click(win, "recent")
        key(win, 0x1b)
        assert value_of(address) == second and user.IsWindowVisible(password)
        click(win, "recent")
        key(win, 0x0d)  # Enter selects the newest address without connecting.
        assert value_of(address) == first and user.IsWindowVisible(password)
        click(win, "recent")
        click(win, "remove_first")
        assert records(path) == [second]
        assert not value_of(address)
        clear(win, False)
        assert records(path) == [second]
        clear(win, True)
        assert not path.exists()
    with viewer(folder) as win:
        assert not value_of(user.GetDlgItem(win, 101))
        click(win, "recent")
        snapshot(win, "history-empty")
        click(win, "connect")  # Returns to the settings panel without submitting.
        first_language = privacy(win)
        about(win, first_language)
        setup_guide(win, first_language)
        click(win, "theme")
        click(win, "language")
        check_grouped_fields(win)
        snapshot(win, "connect-other")
        second_language = privacy(win)
        assert second_language != first_language
        about(win, second_language)
        setup_guide(win, second_language)
        assert not path.exists()

    # Only fictional addresses appear in the screenshot fixture.
    path.write_text("mac-mini.local\talex\nstudio.local:5901\ttaylor\n192.0.2.15\n[2001:db8::42]:5910\n",
                    encoding="utf-16")
    original = path.read_bytes()
    with viewer(folder, upgrade=2) as win, closing(listener()) as server:  # Cancel
        assert not value_of(user.GetDlgItem(win, 101))
        connect(win, server, True, remember=True)
        assert path.read_bytes() == original
    with viewer(folder, upgrade=7) as win:  # Discard
        assert not value_of(user.GetDlgItem(win, 101))
        assert not path.exists()
    path.write_bytes(original)
    with viewer(folder, upgrade=6) as win:  # Import
        assert records(path) == original.decode("utf-16").splitlines()
        snapshot(win, "account")
        click(win, "recent")
        snapshot(win, "history")
        key(win, 0x28)
        key(win, 0x0d)
        assert value_of(user.GetDlgItem(win, 101)) == "studio.local:5901"
        assert value_of(user.GetDlgItem(win, 102)) == "taylor"
        click(win, "reveal")
        user.PostMessageW(user.GetDlgItem(win, 101), 0x100, 0x28, 1)
        wait_for(lambda: send(user.GetDlgItem(win, 103), 0xd2, 0, 0) != 0)
        key(win, 0x28)
        key(win, 0x2e)  # Delete the second address.
        assert all("studio.local:5901" not in line for line in records(path))
        assert not value_of(user.GetDlgItem(win, 101))
        assert not value_of(user.GetDlgItem(win, 102))
        key(win, 0x1b)

    assert not (Path(folder) / "CorgiDesk").exists()
    path.write_text("".join(f"studio-{i}.local:5910\tscreen{i}\n" for i in range(9)) +
                    "remote-screen-sharing-office.example.test:5912\tlong-username\n", encoding="utf-16")
    with viewer(folder, upgrade=6) as win:
        click(win, "language")
        click(win, "recent")
        key(win, 0x26)  # Wrap to the last row in a full list.
        time.sleep(0.1)
        snapshot(win, "history-full")
        key(win, 0x0d)
        assert value_of(user.GetDlgItem(win, 101)) == "remote-screen-sharing-office.example.test:5912"
        assert value_of(user.GetDlgItem(win, 102)) == "long-username"
    # Prefer the most recent existing profile, never fall back after a user clears a list.
    previous = Path(folder) / "KoalaDesk" / "history.txt"
    previous.parent.mkdir()
    previous.write_text("my-corgi.local\talex\n", encoding="utf-16")
    with viewer(folder, upgrade=6) as win:
        assert value_of(user.GetDlgItem(win, 101)) == "my-corgi.local"
        assert records(previous) == ["my-corgi.local\talex"]
    with viewer(folder) as win:
        assert value_of(user.GetDlgItem(win, 102)) == "alex"
    assert not (Path(folder) / "CorgiDesk").exists()
    (Path(folder) / "CorgiDesk").mkdir()
    with viewer(folder) as win:
        assert not value_of(user.GetDlgItem(win, 101))
        assert records(path)
        assert records(previous) == ["my-corgi.local\talex"]


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as settings:
        preferences(settings)
    with tempfile.TemporaryDirectory() as settings, closing(listener()) as one, closing(listener()) as two:
        accounts(settings, one, two)
    with tempfile.TemporaryDirectory() as settings:
        exercise(settings)
    print("Opt-in, DPAPI, immediate deletion, plaintext import and bilingual privacy notice passed")
