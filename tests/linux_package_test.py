"""Post-build checks of installed artifacts, without network or access to a real Mac."""
from pathlib import Path
from subprocess import check_call, check_output
import hashlib
import re
import sys
import tempfile


def check(folder):
    version = (Path(__file__).resolve().parents[1] / "VERSION").read_text().strip()
    manifest = (folder / "SHA256SUMS").read_text().splitlines()
    for line in manifest:
        expected, name = line.split("  ")
        assert Path(name).name == name
        assert hashlib.sha256((folder / name).read_bytes()).hexdigest() == expected
    deb, = folder.glob("*.deb")
    app, = folder.glob("*.AppImage")
    source, = folder.glob("*-source.tar.gz")
    assert {p.name for p in (deb, app, source)} <= {line.split("  ")[1] for line in manifest}
    guide = (folder / "Linux.md").read_text()
    assert deb.name in guide and app.name in guide
    assert check_output(["dpkg-deb", "-f", deb, "Architecture"], text=True).strip() == "amd64"
    with tempfile.TemporaryDirectory() as work:
        target = Path(work)
        check_call(["dpkg-deb", "-x", deb, target])
        docs = target / "usr/share/doc/corgidesk"
        notices = (docs / "THIRD_PARTY.md").read_text(encoding="utf-8")
        for name in re.findall(r"\]\((licenses/[^)]+)\)", notices):
            assert (docs / name).is_file(), name
        assert (docs / "copyright").is_file()
        check_call(["desktop-file-validate", target / "usr/share/applications/corgidesk.desktop"])
        assert (target / "usr/share/icons/hicolor/scalable/apps/corgidesk.svg").is_file()
        assert check_output([target / "usr/bin/CorgiDesk", "--version"], text=True).strip() == version
        assert check_output([app, "--appimage-extract-and-run", "--version"], text=True,
                            cwd=work).strip() == version
        names = check_output(["tar", "-tzf", source], text=True).splitlines()
        for item in ("src/linux/window.cpp", "cmake/Linux.cmake", "tools/package_linux.py", "tests/linux_ui.py"):
            assert any(p.endswith("/" + item) for p in names), item
        assert not any("/.git/" in p or p.endswith("IMPLEMENTATION_PLAN.md") for p in names)


if __name__ == "__main__":
    check(Path(sys.argv[1]).resolve())
