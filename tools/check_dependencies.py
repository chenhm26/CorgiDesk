"""Compare pinned releases with upstream directory listings. Never install or change packages."""
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
UCRT = "https://repo.msys2.org/mingw/ucrt64/"
PACKAGES = {name: (UCRT, f"mingw-w64-ucrt-x86_64-{name}-", "-any.pkg.tar.zst")
            for name in ("nettle", "gmp", "zlib", "webview2-loader")}


def pins():
    deps = (ROOT / "cmake/Dependencies.cmake").read_text(encoding="utf-8")
    versions = dict(re.findall(r"^msys_package\(([\w-]+?)-([\d.]+-\d+) ", deps, re.M))
    if versions.keys() != PACKAGES.keys():
        raise ValueError("Update the dependency check for the current CMake packages")
    return versions


def version_key(version):
    upstream, _, revision = version.partition("-")
    return tuple(map(int, upstream.split("."))), int(revision or 0)


def latest(index, prefix, suffix):
    pattern = r'href="' + re.escape(prefix) + r'(\d+(?:\.\d+)*(?:-\d+)?)' + re.escape(suffix) + '"'
    versions = re.findall(pattern, index)
    if not versions:
        raise ValueError(f"No stable versions found for {prefix} in upstream index")
    return max(versions, key=version_key)


def review():
    indexes = {}
    changed = False
    for name, current in pins().items():
        url, prefix, suffix = PACKAGES[name]
        if url not in indexes:
            indexes[url] = subprocess.check_output(
                ["curl.exe", "--fail", "--silent", "--show-error", "--location", "--proto", "=https",
                 "--max-time", "60", "--max-filesize", "33554432", url]).decode("utf-8")
        available = latest(indexes[url], prefix, suffix)
        print(f"{name}  pinned {current}  upstream {available}")
        if version_key(available) > version_key(current):
            changed = True
    if changed:
        print("Review upstream changes and corresponding sources before updating the pinned hashes.")
    return int(changed)


if __name__ == "__main__":
    sys.exit(review())
