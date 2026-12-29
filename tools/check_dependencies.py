"""Check native package versions or the preview's npm advisories without installing anything."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
PREVIEW = ROOT / "docs" / "产品后续开发规划" / "新版界面设计" / "分栏版"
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
                 "--compressed", "--connect-timeout", "15", "--max-time", "180",
                 "--max-filesize", "33554432", url]).decode("utf-8")
        available = latest(indexes[url], prefix, suffix)
        print(f"{name}  pinned {current}  upstream {available}")
        if version_key(available) > version_key(current):
            changed = True
    if changed:
        print("Review upstream changes and corresponding sources before updating the pinned hashes.")
    return int(changed)


def audit_preview(directory):
    lock = json.loads((directory / "package-lock.json").read_bytes())
    expected = sum(1 for path in lock["packages"] if path)
    if not expected:
        raise ValueError("No npm dependencies in the preview lockfile")
    npm = "npm.cmd" if sys.platform == "win32" else "npm"
    # With offline=true npm can report zero issues without consulting the registry.
    command = [npm, "audit", "--no-offline", "--audit", "--package-lock-only", "--include=dev",
               "--ignore-scripts", "--fetch-timeout=60000", "--fetch-retries=0", "--json"]
    # Retry a missing report once. A completed audit with findings must fail immediately.
    for attempt in range(2):
        result = subprocess.run(command, cwd=directory, stdout=subprocess.PIPE)
        try:
            report = json.loads(result.stdout)
        except json.JSONDecodeError:
            report = None
        if isinstance(report, dict) and "metadata" in report and "error" not in report:
            break
        if attempt:
            raise RuntimeError("npm audit report unavailable after two attempts")
        print("No valid npm audit report received. Retrying once.", file=sys.stderr)
    metadata = report["metadata"]
    checked = metadata["dependencies"]["total"]
    if checked != expected:
        raise ValueError(f"Incomplete npm audit coverage: {checked} of {expected} locked dependencies")
    issues = metadata["vulnerabilities"]["total"]
    print(f"Preview: {checked} locked dependencies, {issues} known vulnerabilities")
    if issues:
        print("Affected packages:", ", ".join(sorted(report["vulnerabilities"])))
    return result.returncode or int(issues > 0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--npm", action="store_true", help="Audit the preview lockfile instead of MSYS2 versions")
    sys.exit(audit_preview(PREVIEW) if parser.parse_args().npm else review())
