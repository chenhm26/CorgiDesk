"""Audit a trusted local AppDir, including plugins not loaded at startup."""
from pathlib import Path
import re
import subprocess
import sys

MAX_GLIBC = (2, 35)
HOST = {"libc.so.6", "libm.so.6", "libmvec.so.1", "libpthread.so.0", "libdl.so.2",
        "librt.so.1", "libresolv.so.2", "libutil.so.1", "libanl.so.1", "ld-linux-x86-64.so.2",
        "libGLdispatch.so.0", "libGLX.so.0", "libGL.so.1"}
ENV = {"PATH": "/usr/bin:/bin", "LC_ALL": "C"}


def command(*args, env=ENV):
    proc = subprocess.run(args, env=env, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if proc.returncode:
        raise ValueError(f"{args}: {proc.stdout}")
    return proc.stdout


def requirements(report):
    # A library can export versions it does not itself require.
    needs = False
    for line in report.splitlines():
        if line.startswith("Version "):
            needs = line.startswith("Version needs section ")
        if needs:
            yield from re.findall(r"\bName:\s+(\S+)", line)


def check_versions(file, report):
    maximum = ()
    for name in requirements(report):
        if not name.startswith("GLIBC_"):
            continue
        if not re.fullmatch(r"GLIBC_[0-9]+(?:\.[0-9]+)+", name):
            raise ValueError(f"{file}: unsupported {name}")
        version = tuple(map(int, name[6:].split(".")))
        if version > MAX_GLIBC:
            raise ValueError(f"{file}: requires {name}, limit GLIBC_2.35")
        maximum = max(maximum, version)
    return maximum


def inspect(file, shipped=None):
    header = command("readelf", "-Wh", file)
    if "ELF64" not in header or "X86-64" not in header:
        raise ValueError(f"{file}: expected ELF64 x86_64")
    if shipped is not None:
        for name in re.findall(r"\(NEEDED\).*?\[(.*?)\]", command("readelf", "-Wd", file)):
            if name not in HOST and name not in shipped:
                raise ValueError(f"{file}: missing bundled dependency {name}")
    report = command("readelf", "-WV", file)
    # C++ versions are resolved against our bundled provider by ldd -r, not
    # capped at a guessed GCC version. Keep the requested versions in CI logs.
    cpp = sorted({name for name in requirements(report) if name.startswith(("GLIBCXX_", "CXXABI_"))})
    if cpp:
        print(file.name, *cpp)
    return check_versions(file, report)


def check_loader(file, lib):
    # ldd is used only on our own build, never on downloaded third-party images.
    report = command("ldd", "-r", file, env=dict(ENV, LD_LIBRARY_PATH=str(lib)))
    if re.search("not found|undefined symbol|cannot open shared object", report):
        raise ValueError(f"{file}: {report}")
    for name, path in re.findall(r"(\S+) => (/.+?) \(0x", report):
        # Host GL drivers can pull in their own X11 dependencies. All direct
        # payload edges are checked independently with DT_NEEDED above.
        if (lib / name).is_file() and Path(path).resolve() != (lib / name).resolve():
            raise ValueError(f"{file}: host shadowed {name}: {path}")


def audit(root):
    root = root.resolve()
    lib = root / "usr/lib"
    main = root / "usr/bin/CorgiDesk"
    shipped = {p.name for p in lib.iterdir() if p.is_file()}
    forbidden = shipped & HOST
    if forbidden:
        raise ValueError(f"Unexpected host libraries: {sorted(forbidden)}")
    paths = []
    errors = []
    for file in sorted(root.rglob("*")):
        if file.is_symlink():
            if not file.resolve(strict=True).is_relative_to(root):
                raise ValueError(f"Escaping link: {file}")
            continue
        if not file.is_file():
            continue
        with file.open("rb") as stream:
            if stream.read(4) != b"\x7fELF":
                if file == main or file.parent == lib or "plugins" in file.relative_to(root).parts:
                    raise ValueError(f"Expected ELF: {file}")
                continue
        paths.append(file)
        try:
            version = inspect(file, shipped)
            print(file.relative_to(root), "GLIBC_" + ".".join(map(str, version)) if version else "-")
        except ValueError as error:
            errors.append(str(error))
    if main not in paths or not any("plugins" in p.relative_to(root).parts for p in paths):
        errors.append("Missing executable or Qt plugins")
    if errors:
        raise ValueError("\n".join(errors))
    for file in paths:
        check_loader(file, lib)
    print(f"Verified {len(paths)} ELFs, including libraries and plugins. Limit GLIBC_2.35.")


if __name__ == "__main__":
    audit(Path(sys.argv[1]))
