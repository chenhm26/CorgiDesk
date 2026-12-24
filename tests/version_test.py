"""Check the actual Windows resources of the viewer, including preview numbers."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import package


def check(executable):
    version = (ROOT / "VERSION").read_text(encoding="ascii").strip()
    assert package.VERSION == version
    # A single executable must contain the pinned loader even outside the build tree.
    loader = executable.parent / "_deps/ucrt64/bin/WebView2Loader.dll"
    if not loader.exists():
        loader = Path.cwd() / "_deps/ucrt64/bin/WebView2Loader.dll"
    ucrt = loader.parent.parent
    image = executable.read_bytes()
    assert loader.read_bytes() in image
    for path in (ROOT / "LICENSE", ROOT / "licenses/remotex-MIT.txt", ROOT / "licenses/winpthreads.txt",
                 ROOT / "licenses/OrchardScreen-MIT.txt",
                 ucrt / "share/licenses/webview2-loader/LICENSE", ucrt / "share/licenses/zlib/LICENSE"):
        assert path.read_bytes() in image, path
    package.check_licenses(executable, ucrt)
    package.check_version(executable, version)
    try:
        package.check_version(executable, "0.0.0-beta.999")
    except ValueError as err:
        assert "version" in str(err).lower()
    else:
        raise AssertionError("The packager accepted an executable with a different version")
    base, _, beta = version.partition("-beta.")
    assert f'version="{base}.{beta or 65535}"'.encode() in executable.read_bytes()
    # Build examples follow VERSION. The homepages point to the last published download.
    for filename in ("USER_GUIDE.md", "USER_GUIDE.en.md"):
        assert package.TAG in (ROOT / filename).read_text(encoding="utf-8")


if __name__ == "__main__":
    check(Path(sys.argv[1]).resolve())
