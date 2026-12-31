"""Create unsigned Linux previews from a single source snapshot in isolated amd64 builds."""
import argparse
import hashlib
import os
import platform
from pathlib import Path
import re
import shutil
from subprocess import DEVNULL, check_call, check_output
import tarfile
from tempfile import TemporaryDirectory

import appimage_abi
from package import ROOT, TAG, VERSION, source_files

NAME = TAG + "-linux-x86_64"
RUNTIME_SHA256 = "617aa77314d57c8b8e4fae9c3f0b35af7b30d5529cb69e98f64f92510ed98a46"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def output(*args, **options):
    return check_output(args, text=True, **options).strip()


def install(build, base):
    check_call(["cmake", "--install", build, "--prefix", "/usr", "--strip"],
               env={**os.environ, "DESTDIR": str(base)})
    if output(base / "usr/bin/CorgiDesk", "--version") != VERSION:
        raise ValueError("Binary and source version differ")
    check_call(["desktop-file-validate", base / "usr/share/applications/corgidesk.desktop"])
    return base / "usr"


def debian(build, tmp, folder):
    base = tmp / "debian/corgidesk"
    install(build, base)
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


def plugins(usr):
    root = Path(output(shutil.which("qtpaths6") or "/usr/lib/qt6/bin/qtpaths6", "--query", "QT_INSTALL_PLUGINS"))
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
    found = {}
    for file in binaries:
        report = appimage_abi.command("ldd", file)
        if "not found" in report:
            raise ValueError(report)
        for name, path in re.findall(r"(\S+) => (/\S+) \(", report):
            if name not in appimage_abi.HOST:
                if name in found and found[name].resolve() != Path(path).resolve():
                    raise ValueError(f"Conflicting library: {name}")
                found[name] = Path(path)
    return found


def notices(usr, files):
    dest = usr / "share/doc/corgidesk/licenses"
    shutil.copy2(ROOT / "licenses/appimage-runtime.txt", dest)
    shutil.copytree("/usr/share/common-licenses", dest / "common-licenses")

    def canonical(path):
        return "/usr" + path if path.startswith("/lib/") else path

    names = {canonical(str(p.resolve())) for p in files}
    packages = set()
    for listing in Path("/var/lib/dpkg/info").glob("*.list"):
        for path in listing.read_text(errors="replace").splitlines():
            path = canonical(path)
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
    # Qt can load OpenSSL dynamically, outside its DT_NEEDED list.
    ssl = Path("/usr/lib/x86_64-linux-gnu/libssl.so.3")
    libs = libraries([usr / "bin/CorgiDesk", *extras, ssl])
    libs.setdefault(ssl.name, ssl)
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
    appimage_abi.inspect(runtime)
    appimage_abi.audit(root)
    blob = tmp / "payload"
    check_call(["mksquashfs", root, blob, "-noappend", "-all-root", "-no-xattrs", "-no-progress",
                "-comp", "zstd", "-processors", "4"])
    result = folder / (NAME + ".AppImage")
    with result.open("xb") as image:
        for part in (runtime, blob):
            with part.open("rb") as f:
                shutil.copyfileobj(f, image)
    result.chmod(0o755)
    if result.stat().st_size > 512 * 1024 * 1024:
        raise ValueError("AppImage exceeds the updater limit")
    check_call([result, "--appimage-extract"], cwd=tmp, stdout=DEVNULL)
    appimage_abi.audit(tmp / "squashfs-root")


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


def component(kind, folder):
    """Internal worker. No network or host build tree is mounted."""
    system = platform.freedesktop_os_release()
    portable = kind == "appimage"
    expected = ("ubuntu", "22.04") if portable else ("debian", "12")
    if ((system["ID"], system["VERSION_ID"]) != expected or output("dpkg", "--print-architecture") != "amd64"
            or (portable and output("getconf", "GNU_LIBC_VERSION") != "glibc 2.35")):
        raise ValueError(f"Expected amd64 {expected}")
    with TemporaryDirectory() as work:
        tmp = Path(work)
        build = tmp / "build"
        options = ["-DCORGIDESK_JAMMY_APPIMAGE=ON", "-DCMAKE_CXX_COMPILER=g++-12"] if portable else []
        check_call(["cmake", "-S", ROOT, "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", *options])
        check_call(["cmake", "--build", build, "--target", "CorgiDesk", "linux_update_test",
                    "linux_ui_test", "linux_tasks_test", "-j", "3"])
        check_call(["ctest", "--test-dir", build, "-R", "^linux_(version|update|desktop|tasks)$",
                    "--output-on-failure", "--no-tests=error"])
        if portable:
            # Exercise the Qt 6.2 dialog path in the actual AppImage builder.
            check_call(["timeout", "30", "xvfb-run", "-a", "-s",
                        "-screen 0 1920x1080x24 -screen 1 2560x1600x24 -extension RANDR -nolisten tcp",
                        "python3", ROOT / "tests/linux_ui.py", build / "linux_ui_test"],
                       cwd=tmp, env={**os.environ, "QT_QPA_PLATFORM": "xcb", "QT_SCREEN_SCALE_FACTORS": "1;1.5",
                                     "CORGIDESK_TEST_MIXED_DPI": "transfer"})
            print("Secondary-screen Finder and transfer checks passed.", flush=True)
            runtime = Path("/runtime-x86_64")
            if digest(runtime) != RUNTIME_SHA256:
                raise ValueError("Unexpected AppImage runtime SHA-256")
            appimage(install(build, tmp / "installed"), runtime, tmp, folder)
        else:
            debian(build, tmp, folder)


def container(base, stage, source, folder, command, mounts=()):
    image = "corgidesk-" + base.replace(":", "-") + "-" + stage
    access = "ro" if stage == "smoke" else "rw"
    print(f"Container: {base} {stage} {command}", flush=True)
    with (source / "tools/linux.Dockerfile").open("rb") as recipe:
        check_call(["docker", "build", "--pull", "--platform=linux/amd64", "--build-arg", "BASE=" + base,
                    "--target", stage, "-t", image, "-"], stdin=recipe)
    check_call(["docker", "run", "--rm", "--platform=linux/amd64", "--network=none",
                "--cap-drop=ALL", "--security-opt=no-new-privileges",
                "--user", f"{os.getuid()}:{os.getgid()}", "-e", "HOME=/tmp", "-w", "/tmp",
                "-v", f"{source}:/src:ro", "-v", f"{folder}:/out:{access}",
                *mounts, image, *command])


def bundle_sources(source, files, folder):
    """Ship the exact source snapshot used by both builders and hash all artifacts."""
    with tarfile.open(folder / (NAME + "-source.tar.gz"), "w:gz") as archive:
        for name in files:
            archive.add(source / name, arcname=NAME + "/" + name)
    for guide in ("Linux.md", "linux-connect.png", "linux-dark.png"):
        shutil.copy2(source / "docs" / guide, folder)
    hashes = [f"{digest(p)}  {p.name}\n" for p in sorted(folder.iterdir())]
    (folder / "SHA256SUMS").write_bytes("".join(hashes).encode("ascii"))


def release(runtime, dist, evidence):
    if digest(runtime) != RUNTIME_SHA256:
        raise ValueError("Unexpected AppImage runtime SHA-256")
    if os.getuid() == 0:
        raise ValueError("Run the portable build as a non-root user with Docker access")
    target = dist / NAME
    if target.exists():
        raise FileExistsError(target)
    files = source_files()
    dist.mkdir(parents=True, exist_ok=True)
    evidence.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=dist) as work:
        tmp = Path(work).resolve()
        folder = tmp / NAME
        folder.mkdir()
        source = tmp / "snapshot"
        for name in files:
            (source / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / name, source / name)
        worker = ["python3", "/src/tools/package_linux.py", "--component"]
        container("ubuntu:22.04", "builder", source, folder, worker + ["appimage"],
                  ["-v", f"{runtime}:/runtime-x86_64:ro"])
        container("debian:12", "builder", source, folder, worker + ["deb"])
        bundle_sources(source, files, folder)
        container("debian:12", "builder", source, folder,
                  ["python3", "/src/tests/linux_package_test.py", "/out"])
        for base in ("ubuntu:22.04", "debian:12", "ubuntu:24.04"):
            container(base, "smoke", source, folder,
                      ["timeout", "65", "xvfb-run", "-a", "-s", "-screen 0 1280x900x24 -nolisten tcp",
                       "python3", "/src/tests/appimage_offline.py", "/out/" + NAME + ".AppImage",
                       "/evidence/" + base.replace(":", "-") + ".png"],
                      ["-v", f"{evidence}:/evidence:rw"])
        folder.rename(target)
    print(target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, nargs="?", help="Build directory for --native-deb only")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native-deb", action="store_true", help="Only build a distribution-specific DEB")
    mode.add_argument("--portable", type=Path, metavar="RUNTIME", help="Build and test both packages using Docker")
    mode.add_argument("--component", choices=["appimage", "deb"], help=argparse.SUPPRESS)
    parser.add_argument("--dist", type=Path, default=ROOT / "dist")
    parser.add_argument("--evidence", type=Path, default=ROOT / "build-evidence")
    args = parser.parse_args()
    if bool(args.build) != args.native_deb:
        parser.error("Use BUILD --native-deb or --portable RUNTIME for the split build")
    if args.native_deb:
        native_deb(args.build, args.dist)
    elif args.component:
        component(args.component, Path("/out"))
    else:
        release(args.portable.resolve(), args.dist.resolve(), args.evidence.resolve())
