"""Create a Windows package and matching, offline-buildable sources."""
import argparse
import ctypes
import hashlib
import io
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
from tempfile import TemporaryDirectory
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

if __package__:
    from . import verify_release
else:
    import verify_release

ROOT = Path(__file__).resolve().parents[1]
VERSION = (ROOT / "VERSION").read_text(encoding="ascii").strip()
if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+(-beta\.[1-9][0-9]*)?", VERSION):
    raise ValueError("Invalid VERSION")
TAG = f"CorgiDesk-v{VERSION}"
BINARY_RELEASE = tuple(map(int, VERSION.split("-")[0].split("."))) >= (0, 14, 0)


def linux_release(version):
    release, _, beta = version.partition("-beta.")
    core = tuple(map(int, release.split(".")))
    return core > (0, 14, 0) or (core == (0, 14, 0) and (not beta or int(beta) >= 32))


LINUX_RELEASE = linux_release(VERSION)
SOURCES = {
    "webview2-loader-1.0.3912.50-1": "8e6cb67b0c82e8ede14f722873ca659da8a149499ed9988699a26c106bca79f4",
    "gmp-6.3.0-3": "b6c3b65a1d7139fd143b1bc5dd210e59cf5ec8b846692a044732bddfcfe24770",
    "nettle-4.0-1": "453187e86139bce3c5b94542cc709ead7f523f0fc33ce4cc2b8fe9d5a9719cdd",
    "zlib-1.4-3": "eb1622b2b3d51f1f9e9ad763a681338730a2a2b8c1adafdd4f3a5bd5388dca65",
}


def check_version(executable, expected):
    """Inspect the Windows resource without running the selected program."""
    api = ctypes.windll.version
    path = str(executable)
    size = api.GetFileVersionInfoSizeW(path, None)
    info = ctypes.create_string_buffer(size)
    if not size or not api.GetFileVersionInfoW(path, 0, size, info):
        raise ValueError(f"Missing version resource in {path}")
    for field, value in (("ProductName", "CorgiDesk"), ("FileVersion", expected), ("ProductVersion", expected)):
        key = "\\StringFileInfo\\040904B0\\" + field
        result, length = ctypes.c_wchar_p(), ctypes.c_uint()
        if not api.VerQueryValueW(info, key, ctypes.byref(result), ctypes.byref(length)) or result.value != value:
            raise ValueError(f"Version check failed: expected {field}={value}, got {result.value!r}")


def check_licenses(executable, ucrt):
    """Reject stale standalone builds missing the matching license texts."""
    image = executable.read_bytes()
    for path in (ROOT / "LICENSE", ROOT / "licenses/remotex-MIT.txt", ROOT / "licenses/winpthreads.txt",
                 ROOT / "licenses/OrchardScreen-MIT.txt",
                 ucrt / "share/licenses/webview2-loader/LICENSE", ucrt / "share/licenses/zlib/LICENSE"):
        terms = path.read_bytes()
        if not terms.strip() or terms not in image:
            raise ValueError(f"Missing or outdated embedded license: {path.name}")


def check_documents(executable):
    """Compare the actual RCDATA shown in the app with the files being shipped."""
    api = ctypes.WinDLL("kernel32", use_last_error=True)
    handle = ctypes.c_void_p
    api.LoadLibraryExW.argtypes = [ctypes.c_wchar_p, handle, ctypes.c_uint32]
    api.LoadLibraryExW.restype = handle
    api.FindResourceW.argtypes = [handle, handle, handle]
    api.FindResourceW.restype = handle
    api.SizeofResource.argtypes = [handle, handle]
    api.SizeofResource.restype = ctypes.c_uint32
    api.LoadResource.argtypes = [handle, handle]
    api.LoadResource.restype = handle
    api.LockResource.argtypes = [handle]
    api.LockResource.restype = handle
    api.FreeLibrary.argtypes = [handle]

    # Map the EXE as data and image resources only. Never run its entry point.
    module = api.LoadLibraryExW(str(executable.resolve()), None, 0x02 | 0x20)
    if not module:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        for identifier, name in ((30, "PRIVACY.md"), (31, "PRIVACY.en.md"),
                                 (37, "CHANGELOG.md"), (38, "SIGNING.md")):
            expected = (ROOT / name).read_bytes()
            resource = api.FindResourceW(module, identifier, 10)  # RT_RCDATA
            data = api.LoadResource(module, resource) if resource else None
            pointer = api.LockResource(data) if data else None
            if (not pointer or not expected.strip() or api.SizeofResource(module, resource) != len(expected)
                    or ctypes.string_at(pointer, len(expected)) != expected):
                raise ValueError(f"Missing or outdated embedded {name}. Rebuild the Release target.")
    finally:
        api.FreeLibrary(module)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def dependencies(build):
    cache = ROOT / "vendor-cache"
    offline = cache.is_dir()
    if not offline:
        cache = build / "downloads"
    cmake = (ROOT / "cmake/Dependencies.cmake").read_text()
    for name, checksum in SOURCES.items():
        source = cache / f"mingw-w64-{name}.src.tar.zst"
        if not source.exists() and not offline:
            url = "https://repo.msys2.org/mingw/sources/" + source.name
            temp = source.with_suffix(".part")
            subprocess.run(["curl.exe", "--fail", "--location", "--proto", "=https",
                            "--retry", "2", "--max-time", "120", "--output", str(temp), url], check=True)
            if digest(temp) != checksum:
                raise ValueError(f"Unexpected source archive: {source.name}")
            temp.replace(source)
        if digest(source) != checksum:
            raise ValueError(f"Source hash mismatch: {source.name}")
        yield source
        binary = cache / f"mingw-w64-ucrt-x86_64-{name}-any.pkg.tar.zst"
        if f"msys_package({name} {digest(binary)})" not in cmake:
            raise ValueError(f"Binary hash mismatch: {binary.name}")
        yield binary


READMES = ("README.md", "README.zh-CN.md") if BINARY_RELEASE else ("README.md", "README.en.md")
GUIDES = ("USER_GUIDE.md", "USER_GUIDE.en.md", "SHORTCUTS.md", "SHORTCUTS.en.md",
          "AWAY.md", "AWAY.en.md", "TAILSCALE.md", "TAILSCALE.en.md") if BINARY_RELEASE else ()
COMMON = ["VERSION", "LICENSE", "SECURITY.md", "SIGNING.md", "CHANGELOG.md", "BRANDING.md",
          "THIRD_PARTY.md", "COMPATIBILITY.md", "docs/first-session.gif", *READMES, *GUIDES,
          "docs/Linux.md", "docs/linux-connect.png", "docs/linux-dark.png",
          "PRIVACY.md", "PRIVACY.en.md",
          "MAC_SETUP.md", "MAC_SETUP.en.md",
          "docs/setup-zh-1.png", "docs/setup-zh-2.png", "docs/setup-zh-3.png", "docs/setup-zh-4.png",
          "docs/setup-en-1.png", "docs/setup-en-2.png", "docs/setup-en-3.png", "docs/setup-en-4.png",
          "docs/about.png", "docs/about.en.png",
          "docs/devices.png", "docs/devices.en.png",
          "docs/smartscreen.png", "docs/smartscreen.en.png",
          "assets/icon.svg", "docs/connect.png", "docs/connect.en.png",
          "docs/clipboard.png", "docs/clipboard.en.png", "docs/history.png", "docs/toolbar.png", "docs/toolbar.en.png",
          "docs/connect.dark.png", "docs/connect.dark.en.png", "docs/toolbar.dark.png", "docs/toolbar.dark.en.png",
          "docs/privacy.png", "docs/privacy.dark.png", "docs/privacy.en.png", "docs/icons.gif",
          "licenses/appimage-runtime.txt", "licenses/winpthreads.txt", "licenses/remotex-MIT.txt", "licenses/OrchardScreen-MIT.txt"]

SOURCE_ONLY = [".gitattributes", ".gitignore", "CMakeLists.txt", "CONTRIBUTING.md",
               "assets/corgidesk.desktop", ".github/workflows/linux.yml",
               "tools/package_linux.py", "tools/appimage_abi.py", "tools/linux.Dockerfile",
               "cmake/Dependencies.cmake", "cmake/Linux.cmake", "cmake/ProtocolTests.cmake",
               ".github/workflows/windows.yml", ".github/workflows/dependencies.yml",
               ".github/dependabot.yml", ".github/pull_request_template.md",
               ".github/ISSUE_TEMPLATE/bug_report.md", ".github/ISSUE_TEMPLATE/feature_request.md",
               ".github/ISSUE_TEMPLATE/first_connection.md",
               "tools/package.py", "tools/publish_release.py", "tools/verify_release.py",
               "tools/sign.ps1", "tools/check_dependencies.py"]
SENSITIVE = re.compile(r"-----BEGIN (?:[A-Z0-9]+ )*PRIVATE KEY(?: BLOCK)?-----|gh[pousr]_[\w]{30,}|github_pat_[\w]{40,}"
                       r"|\b[a-z]:[\\/]+(?:Users|MyData)[\\/]+|[\w.+-]+@[\w.-]+\.[a-z]{2,}", re.I)


def check_text(name, text):
    if SENSITIVE.search(text):
        raise ValueError(f"Review possible private data in {name} before packaging")


def source_files():
    # The offline build has no Git metadata. Use the same narrow file list in both cases.
    files = COMMON + SOURCE_ONLY
    for pattern in ("assets/*.ico", "assets/*.rc.in", "assets/*.manifest.in", "assets/*.wav", "assets/home-*.png",
                    "src/*.hpp", "src/*.cpp", "src/linux/*.hpp", "src/linux/*.cpp", "tests/*.py", "tests/*.cpp"):
        files.extend(p.relative_to(ROOT).as_posix() for p in sorted(ROOT.glob(pattern)))
    if (ROOT / ".git").exists():
        tracked = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT).decode("utf-8").split("\0")
        if set(files) - set(tracked):
            raise ValueError("Untracked release inputs. Review git status before packaging.")
    for name in files:
        path = ROOT / name
        if path.is_symlink() or not path.resolve().is_relative_to(ROOT) or not path.is_file():
            raise ValueError(f"Invalid release input: {name}")
        if path.suffix not in {".png", ".gif", ".wav", ".ico"}:
            check_text(name, path.read_text(encoding="utf-8"))
    return files


def sign(executable, thumbprint, timestamp):
    shell = shutil.which("pwsh.exe") or "powershell.exe"
    subprocess.run([shell, "-NoProfile", "-NonInteractive", "-File",
                    str(ROOT / "tools/sign.ps1"), "-Executable", str(executable),
                    "-Thumbprint", thumbprint, "-TimestampServer", timestamp], check=True)


def check_release_identity(listing, fingerprint):
    # GnuPG --with-colons puts the primary fingerprint first and UIDs in field 10.
    records = [line.split(b":") for line in listing.splitlines()]
    primary = next((row[9] for row in records if row[0] == b"fpr" and len(row) > 9), None)
    names = [row[9] if len(row) > 9 else b"" for row in records if row[0] == b"uid"]
    if (sum(row[0] == b"pub" for row in records) != 1 or primary != fingerprint.encode("ascii")
            or names != [b"CorgiDesk Release"] or any(row[0] in (b"uat", b"sec") for row in records)):
        raise ValueError("Use a dedicated primary key with only the identity 'CorgiDesk Release'")


def stage_public_key(folder, fingerprint):
    gpg = [verify_release.gpg_program(), "--no-options", "--batch"]
    # export-minimal retains other identities. Inspect the actual export in memory.
    options = ["--armor", "--export-options", "export-minimal,no-export-attributes", "--export", fingerprint]
    public_key = subprocess.run(gpg + options, capture_output=True, check=True).stdout
    if not public_key.startswith(b"-----BEGIN PGP PUBLIC KEY BLOCK-----"):
        raise ValueError("No exportable GPG public key for the requested fingerprint")
    listing = subprocess.run(gpg + ["--with-colons", "--show-keys"], input=public_key,
                             capture_output=True, check=True).stdout
    check_release_identity(listing, fingerprint)
    (folder / verify_release.PUBLIC_KEY).write_bytes(public_key)


def sign_manifest(folder, fingerprint, name=verify_release.MANIFEST):
    gpg = [verify_release.gpg_program(), "--no-options", "--batch", "--armor"]
    manifest = (folder / name).read_bytes()
    signature = subprocess.run(gpg + ["--local-user", fingerprint, "--digest-algo", "SHA256",
                                     "--detach-sign", "--output", "-"],
                               input=manifest, stdout=subprocess.PIPE, check=True).stdout
    (folder / (name + ".asc")).write_bytes(signature)
    if name == verify_release.LINUX_MANIFEST:
        verify_release.verify_linux(folder, fingerprint, TAG)
    else:
        verify_release.verify(folder, fingerprint)


def stage_linux(folder, linux_dir):
    """Check the exact Linux build inputs before signing its two public files."""
    names = verify_release.linux_files(TAG)
    prefix = f"{TAG}-linux-x86_64"
    source = f"{prefix}-source.tar.gz"
    hashes = verify_release.checksums((linux_dir / "SHA256SUMS").read_bytes())
    if not {*names, source} <= hashes.keys():
        raise ValueError("Missing Linux build checksums")
    verify_release.check_hashes(linux_dir, hashes, [source])
    with ZipFile(folder / f"{TAG}-repository.zip") as snapshot, tarfile.open(linux_dir / source, "r:gz") as archive:
        expected = {prefix + "/" + name.removeprefix(TAG + "/"): name for name in snapshot.namelist()}
        for member in archive:
            target = expected.pop(member.name, None)
            if (not target or not member.isfile() or member.size != snapshot.getinfo(target).file_size
                    or archive.extractfile(member).read() != snapshot.read(target)):
                raise ValueError(f"Linux source differs from the signed snapshot at {member.name}")
        if expected:
            raise ValueError("Incomplete Linux source snapshot")
    for name in names:
        if (linux_dir / name).is_symlink():
            raise ValueError(f"Unexpected symbolic link: {name}")
        shutil.copyfile(linux_dir / name, folder / name)
    verify_release.check_hashes(folder, hashes, names)
    alias = verify_release.catalog_alias(TAG)
    if alias:
        shutil.copyfile(folder / names[1], folder / alias)
        verify_release.check_hashes(folder, {alias: hashes[names[1]]}, [alias])
    # Older Windows updaters require exactly four entries in SHA256SUMS.txt.
    # Binding that manifest also binds Linux to the same canonical Git snapshot.
    lines = "".join(f"{digest(folder / name)}  {name}\n" for name in [*names, verify_release.MANIFEST])
    (folder / verify_release.LINUX_MANIFEST).write_bytes(lines.encode("ascii"))


def repository_bytes(entries):
    """Canonical source snapshot, reproducible from a Git tag on any release machine."""
    output = io.BytesIO()
    with ZipFile(output, "w") as archive:
        for name, data in sorted(entries):
            info = ZipInfo(f"{TAG}/{name}", (1980, 1, 1, 0, 0, 0))
            info.create_system = 0
            info.external_attr = 0x20
            archive.writestr(info, data)  # ZIP_STORED avoids compressor-version differences.
    return output.getvalue()


def write_sources(folder, files, archives):
    source = folder / f"{TAG}-source.zip"
    repository = folder / f"{TAG}-repository.zip"
    entries = []
    with ZipFile(source, "w", compression=ZIP_DEFLATED) as src:
        for path in files:
            entry = f"{TAG}/{path}"
            data = (ROOT / path).read_bytes()
            src.writestr(entry, data)
            entries.append((path, data))
        for path in archives:
            src.write(path, f"{TAG}/vendor-cache/{path.name}")
    repository.write_bytes(repository_bytes(entries))
    return source, repository


def verify_rebuild(source, executable):
    # Build the exact archive we will distribute, not a second read of the checkout.
    before = digest(source)
    with TemporaryDirectory() as temp:
        project = Path(temp) / TAG
        build = Path(temp) / "build"
        with ZipFile(source) as archive:
            archive.extractall(temp)
        if not (project / "vendor-cache").is_dir():
            raise ValueError("Offline source archive lacks vendor-cache")
        subprocess.run(["cmake", "-S", str(project), "-B", str(build), "-G", "Ninja",
                        "-DCMAKE_BUILD_TYPE=Release", "-DBUILD_TESTING=OFF"], cwd=temp, check=True)
        subprocess.run(["cmake", "--build", str(build), "--target", "CorgiDesk", "--parallel", "4"],
                       cwd=temp, check=True)
        if before != digest(source) or digest(build / "CorgiDesk.exe") != digest(executable):
            raise ValueError("Release EXE does not match the offline source rebuild. Rebuild before signing.")


def write_portable(build, executable, source, signed):
    portable = executable.parent / f"{TAG}-windows-x64.zip"
    info = (f"CorgiDesk v{VERSION}  Windows x64\n"
            f"Authenticode: {'signed and verified' if signed else 'unsigned'}\n"
            f"Corresponding source: https://github.com/chenhm26/CorgiDesk/tree/v{VERSION}\n"
            f"License: GPL-2.0-or-later\n")
    with ZipFile(source) as src, ZipFile(portable, "w", compression=ZIP_DEFLATED) as binary:
        binary.write(executable, "CorgiDesk.exe")
        binary.writestr("BUILD.txt", info)
        for path in COMMON:
            binary.writestr(path, src.read(f"{TAG}/{path}"))
        binary.write(build / "_deps/ucrt64/share/licenses/webview2-loader/LICENSE", "licenses/webview2-loader/LICENSE")
        binary.write(build / "_deps/ucrt64/share/licenses/zlib/LICENSE", "licenses/zlib/LICENSE")
    return portable


def write_checksums(standalone, portable, source, repository):
    for archive in (portable, source, repository):
        with ZipFile(archive) as check:
            if check.testzip() is not None:
                raise ValueError(f"Corrupt archive: {archive}")
    hashes = "".join(f"{digest(p)}  {p.name}\n" for p in (standalone, portable, source, repository))
    (standalone.parent / verify_release.MANIFEST).write_text(hashes, encoding="ascii")
    return hashes


def bundle(build, output_root, thumbprint=None, timestamp=None, gpg_fingerprint=None, linux_dir=None):
    output = output_root / TAG
    if output.exists():
        raise FileExistsError(f"Refusing to overwrite {output}. Use a new version or a separate output root.")
    signing_requested = thumbprint is not None or timestamp is not None
    if signing_requested and not (thumbprint and timestamp):
        raise ValueError("Provide both --sign-with and --timestamp-server for Authenticode signing")
    if gpg_fingerprint is not None:
        gpg_fingerprint = verify_release.fingerprint(gpg_fingerprint)
        if LINUX_RELEASE and linux_dir is None:
            raise ValueError("Provide --linux-dir to sign this release")
    if linux_dir is not None and not LINUX_RELEASE:
        raise ValueError("This version predates Linux binary releases")
    executable = build / "CorgiDesk.exe"
    if not executable.is_file():
        raise FileNotFoundError("Build the Release target first")
    check_version(executable, VERSION)
    check_licenses(executable, build / "_deps/ucrt64")
    check_documents(executable)
    files = source_files()
    archives = list(dependencies(build))
    output_root.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=output_root) as temporary:
        folder = Path(temporary) / TAG
        folder.mkdir()
        if gpg_fingerprint:
            stage_public_key(folder, gpg_fingerprint)
        standalone = folder / "CorgiDesk.exe"
        shutil.copyfile(executable, standalone)
        source, repository = write_sources(folder, files, archives)
        if thumbprint or gpg_fingerprint:
            verify_rebuild(source, standalone)
        if thumbprint:
            sign(standalone, thumbprint, timestamp)
        portable = write_portable(build, standalone, source, bool(thumbprint))
        hashes = write_checksums(standalone, portable, source, repository)
        if linux_dir is not None:
            stage_linux(folder, linux_dir)
        if gpg_fingerprint:
            sign_manifest(folder, gpg_fingerprint)
            if linux_dir is not None:
                sign_manifest(folder, gpg_fingerprint, verify_release.LINUX_MANIFEST)
        folder.rename(output)
    print(hashes)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", nargs="?", type=Path, default=Path("build"))
    parser.add_argument("--output-root", type=Path, default=ROOT / "dist")
    parser.add_argument("--sign-with", help="Code signing certificate thumbprint in the Windows personal store")
    parser.add_argument("--timestamp-server", help="Timestamp URL supplied by the certificate provider")
    parser.add_argument("--gpg-fingerprint", help="Sign SHA256SUMS.txt with this full GPG primary fingerprint")
    parser.add_argument("--linux-dir", type=Path, help="Tested output directory from package_linux.py")
    args = parser.parse_args()
    bundle(args.build.resolve(), args.output_root.resolve(), args.sign_with, args.timestamp_server,
           args.gpg_fingerprint, args.linux_dir)
