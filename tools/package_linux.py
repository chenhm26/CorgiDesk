"""Create unsigned Linux previews from a tested Debian x86_64 build."""
import argparse
import hashlib
import os
import platform
from pathlib import Path
import re
import shutil
from subprocess import check_call, check_output
import tarfile
from tempfile import TemporaryDirectory

from package import ROOT, TAG, VERSION, source_files

NAME = TAG + "-linux-x86_64"
RUNTIME_SHA256 = "617aa77314d57c8b8e4fae9c3f0b35af7b30d5529cb69e98f64f92510ed98a46"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def output(*args, **options):
    return check_output(args, text=True, **options).strip()


def debian(build, tmp, folder):
    base = tmp / "debian/corgidesk"
    check_call(["cmake", "--install", build, "--prefix", "/usr", "--strip"],
               env={**os.environ, "DESTDIR": str(base)})
    if output(base / "usr/bin/CorgiDesk", "--version") != VERSION:
        raise ValueError("Binary and source version differ")
    check_call(["desktop-file-validate", base / "usr/share/applications/corgidesk.desktop"])
    (tmp / "debian/control").write_text("Source: corgidesk\n")
    meta = base / "DEBIAN"
    meta.mkdir()
    libraries = output("dpkg-shlibdeps", "-O", "-edebian/corgidesk/usr/bin/CorgiDesk", cwd=tmp)
    deps = libraries.removeprefix("shlibs:Depends=")
    if deps == libraries or "\n" in deps:
        raise ValueError("Invalid library dependencies")
    (meta / "control").write_text(f"""Package: corgidesk
Version: {VERSION.replace('-beta.', '~beta.')}
Section: net
Priority: optional
Architecture: amd64
Maintainer: CorgiDesk contributors
Depends: {deps}, qt6-qpa-plugins, qt6-wayland, qt6-image-formats-plugins
Recommends: fonts-noto-cjk | fonts-wqy-zenhei
Suggests: avahi-utils, gnome-keyring
Description: Native macOS Screen Sharing client for Linux
 CorgiDesk supports encrypted Apple screen sharing, virtual displays,
 file transfer and remote audio on X11 and Wayland.
""")
    check_call(["dpkg-deb", "--root-owner-group", "--build", base, folder / (NAME + ".deb")])
    return base / "usr"


def plugins(usr):
    root = Path(output("qtpaths6", "--query", "QT_INSTALL_PLUGINS"))
    patterns = ("platforms/libqxcb.so", "platforms/libqwayland-*.so", "platforms/libqoffscreen.so",
                "tls/libqopensslbackend.so", "iconengines/libqsvgicon.so", "imageformats/libqsvg.so", "imageformats/libqjpeg.so",
                "imageformats/libqtiff.so", "platforminputcontexts/*.so", "wayland-decoration-client/*.so",
                "wayland-shell-integration/libxdg-shell.so", "wayland-graphics-integration-client/libqt-plugin-wayland-egl.so")
    for pattern in patterns:
        files = sorted(root.glob(pattern))
        if not files:
            raise FileNotFoundError(pattern)
        for file in files:
            target = usr / "plugins" / file.relative_to(root)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(file, target)
            yield file


def libraries(binaries):
    # Keep glibc and graphics driver interfaces on the host.
    system = {"libc.so.6", "libm.so.6", "libpthread.so.0", "libdl.so.2", "librt.so.1",
              "libresolv.so.2", "libutil.so.1", "libanl.so.1", "libGLdispatch.so.0", "libGLX.so.0",
              "libGL.so.1"}
    found = {}
    for file in binaries:
        report = output("ldd", file)
        if "not found" in report:
            raise ValueError(report)
        for name, path in re.findall(r"(\S+) => (/\S+) \(", report):
            if name not in system:
                found[name] = Path(path)
    return found


def notices(usr, files):
    dest = usr / "share/doc/corgidesk/licenses"
    shutil.copy2(ROOT / "licenses/appimage-runtime.txt", dest)
    shutil.copytree("/usr/share/common-licenses", dest / "common-licenses")
    names = {str(p.resolve()) for p in files}
    packages = set()
    for listing in Path("/var/lib/dpkg/info").glob("*.list"):
        for path in listing.read_text(errors="replace").splitlines():
            if path.startswith("/lib/"):
                path = "/usr" + path
            if path in names:
                packages.add(listing.stem.split(":")[0])
                names.remove(path)
    if names:
        raise ValueError(f"Unknown library packages for {names}")
    for package in packages:
        shutil.copyfile(Path("/usr/share/doc") / package / "copyright", dest / (package + ".txt"))
    versions = output("dpkg-query", "-W", "-f=${binary:Package} ${Version} ${source:Package} ${source:Version}\n",
                      *sorted(packages))
    (dest / "PACKAGES.txt").write_text(versions + "\n")


def appimage(usr, runtime, tmp, folder):
    root = tmp / "AppDir"
    root.mkdir()
    usr = shutil.copytree(usr, root / "usr")
    extras = list(plugins(usr))
    libs = libraries([usr / "bin/CorgiDesk", *extras])
    (usr / "lib").mkdir()
    for name, file in libs.items():
        shutil.copy2(file, usr / "lib" / name)
    notices(usr, [*extras, *libs.values()])
    (usr / "bin/qt.conf").write_text("[Paths]\nPrefix=..\nPlugins=plugins\n")
    shutil.copy2(usr / "share/applications/corgidesk.desktop", root)
    check_call(["rsvg-convert", ROOT / "assets/icon.svg", "-o", root / "corgidesk.png"])
    (root / ".DirIcon").symlink_to("corgidesk.png")
    (root / "fonts.conf").write_text(
        '<fontconfig><dir>/usr/share/fonts</dir><dir>/usr/local/share/fonts</dir>'
        '<dir prefix="xdg">fonts</dir><cachedir prefix="xdg">fontconfig</cachedir></fontconfig>')
    launcher = root / "AppRun"
    launcher.write_text("""#!/bin/sh
set -eu
base=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
export LD_LIBRARY_PATH="$base/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
if [ ! -r /etc/fonts/fonts.conf ] && [ -z "${FONTCONFIG_FILE:-}" ]; then
    export FONTCONFIG_FILE="$base/fonts.conf"
fi
export QT_PLUGIN_PATH="$base/usr/plugins"
export QT_QPA_PLATFORM_PLUGIN_PATH="$base/usr/plugins/platforms"
exec "$base/usr/bin/CorgiDesk" "$@"
""")
    launcher.chmod(0o755)
    blob = tmp / "payload"
    check_call(["mksquashfs", root, blob, "-noappend", "-all-root", "-no-xattrs", "-no-progress",
                "-comp", "zstd", "-processors", "4"])
    result = folder / (NAME + ".AppImage")
    with result.open("xb") as image:
        for part in (runtime, blob):
            with part.open("rb") as f:
                shutil.copyfileobj(f, image)
    result.chmod(0o755)


def native_deb(build, dist):
    """Build against the target distribution's own FFmpeg and Qt ABIs."""
    if output("dpkg", "--print-architecture") != "amd64":
        raise ValueError("This package is for amd64")
    system = platform.freedesktop_os_release()
    suffix = system["ID"] + system["VERSION_ID"]
    if not re.fullmatch(r"[a-z0-9.]+", suffix):
        raise ValueError("Unexpected distribution ID or version")
    target = dist / (NAME + "-" + suffix)
    if target.exists():
        raise FileExistsError(target)
    dist.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=dist) as work:
        tmp = Path(work).resolve()
        folder = tmp / target.name
        folder.mkdir()
        debian(build.resolve(), tmp, folder)
        deb = folder / (target.name + ".deb")
        (folder / (NAME + ".deb")).rename(deb)
        (folder / "SHA256SUMS").write_text(f"{digest(deb)}  {deb.name}\n")
        folder.rename(target)
    print(target)


def release(build, runtime, dist):
    if output("dpkg", "--print-architecture") != "amd64":
        raise ValueError("The pinned AppImage runtime requires amd64")
    if digest(runtime) != RUNTIME_SHA256:
        raise ValueError("Unexpected AppImage runtime SHA-256")
    target = dist / NAME
    if target.exists():
        raise FileExistsError(target)
    files = source_files()
    dist.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=dist) as work:
        tmp = Path(work).resolve()
        folder = tmp / NAME
        folder.mkdir()
        usr = debian(build.resolve(), tmp, folder)
        appimage(usr, runtime, tmp, folder)
        with tarfile.open(folder / (NAME + "-source.tar.gz"), "w:gz") as archive:
            for name in files:
                archive.add(ROOT / name, arcname=NAME + "/" + name)
        for guide in ("Linux.md", "linux-connect.png", "linux-dark.png"):
            shutil.copy2(ROOT / "docs" / guide, folder)
        hashes = [f"{digest(p)}  {p.name}\n" for p in sorted(folder.iterdir())]
        (folder / "SHA256SUMS").write_text("".join(hashes))
        check_call(["python3", ROOT / "tests/linux_package_test.py", folder])
        folder.rename(target)
    print(target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("runtime", type=Path, nargs="?")
    parser.add_argument("--native-deb", action="store_true", help="Only build a distribution-specific DEB")
    parser.add_argument("--dist", type=Path, default=ROOT / "dist")
    args = parser.parse_args()
    if args.native_deb and not args.runtime:
        native_deb(args.build, args.dist)
    elif args.runtime and not args.native_deb:
        release(args.build, args.runtime, args.dist)
    else:
        parser.error("Provide either the pinned AppImage runtime or --native-deb")
