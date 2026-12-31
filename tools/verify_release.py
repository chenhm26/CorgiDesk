"""Verify a CorgiDesk download using an independently trusted GPG fingerprint."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory

MANIFEST = "SHA256SUMS.txt"
SIGNATURE = MANIFEST + ".asc"
LINUX_MANIFEST = "SHA256SUMS-linux.txt"
LINUX_SIGNATURE = LINUX_MANIFEST + ".asc"
PUBLIC_KEY = "CorgiDesk-release-key.asc"


def gpg_program():
    if os.name == "nt":
        # Do not search the download directory for an executable.
        paths = [Path(p) / "gpg.exe" for p in os.get_exec_path() if Path(p).is_absolute()]
        paths.append(Path(os.environ["ProgramFiles"]) / "Git/usr/bin/gpg.exe")
        for path in paths:
            if path.is_file() and path.parent.resolve() != Path.cwd():
                return str(path)
    elif program := shutil.which("gpg"):
        return program
    raise FileNotFoundError("Install GnuPG to verify release signatures")


def fingerprint(value):
    compact = "".join(value.split()).upper()
    if not re.fullmatch(r"[A-F0-9]{40}", compact):
        raise ValueError("Use the full 40-hex-digit primary fingerprint from a trusted channel")
    return compact


def checksums(manifest):
    lines = manifest.decode("ascii").splitlines()
    hashes = {}
    for line in lines:
        match = re.fullmatch(r"([0-9a-f]{64})  (.+)", line)
        if not match or match[2] in hashes:
            raise ValueError("Invalid or duplicate checksum entry")
        hashes[match[2]] = match[1]
    return hashes


def check_hashes(folder, hashes, names):
    for name in names:
        path = folder / name
        if path.is_symlink() or hashlib.sha256(path.read_bytes()).hexdigest() != hashes[name]:
            raise ValueError(f"SHA-256 mismatch or symbolic link: {name}")


def check_files(folder, manifest, only=None, *, public_only=False):
    if only is not None and public_only:
        raise ValueError("Choose a single download or the public files")
    hashes = checksums(manifest)
    tag = next((name.removesuffix("-source.zip") for name in hashes if name.endswith("-source.zip")), "")
    if not re.fullmatch(r"CorgiDesk-v[0-9]+\.[0-9]+\.[0-9]+(-beta\.[1-9][0-9]*)?", tag):
        raise ValueError("Missing or invalid release version")
    if set(hashes) != {"CorgiDesk.exe", f"{tag}-windows-x64.zip", f"{tag}-source.zip", f"{tag}-repository.zip"}:
        raise ValueError("Expected one executable and three archives of the same version")
    if only is not None and only not in hashes:
        raise ValueError("Requested download is not listed in the signed manifest")
    names = [only] if only is not None else list(hashes)
    if public_only:
        names = ["CorgiDesk.exe", f"{tag}-windows-x64.zip"]
    check_hashes(folder, hashes, names)
    return names


def linux_files(tag):
    return [f"{tag}-linux-x86_64.{extension}" for extension in ("deb", "AppImage")]


def catalog_alias(tag):
    """Exact extra download name. The signed three-line protocol is immutable for old clients."""
    match = re.fullmatch(r"CorgiDesk-v([0-9]+)\.([0-9]+)\.([0-9]+)(?:-beta\.([1-9][0-9]*))?", tag)
    if not match:
        raise ValueError("Invalid version tag")
    core = tuple(map(int, match.groups()[:3]))
    if core < (0, 14, 0) or (core == (0, 14, 0) and match[4] and int(match[4]) <= 33):
        return None
    return tag + "-x86_64.AppImage"


def check_linux(folder, manifest, tag=None, only=None):
    # Match linuxDigest: three LF-terminated records, with optional CR before each LF.
    if len(manifest) > 4096 or manifest.count(b"\n") != 3 or not manifest.endswith(b"\n"):
        raise ValueError("Invalid Linux manifest size or line endings")
    hashes = checksums(manifest)
    if tag is None:
        suffix = "-linux-x86_64.deb"
        tag = next((name.removesuffix(suffix) for name in hashes if name.endswith(suffix)), "")
    if not re.fullmatch(r"CorgiDesk-v[0-9]+\.[0-9]+\.[0-9]+(-beta\.[1-9][0-9]*)?", tag):
        raise ValueError("Missing or invalid Linux release version")
    names = linux_files(tag)
    if list(hashes) != [*names, MANIFEST]:
        raise ValueError("Expected the matching DEB, AppImage and Windows manifest")
    alias = catalog_alias(tag)
    if alias:
        # Bind the one allowed alternate spelling to the authenticated legacy digest.
        hashes[alias] = hashes[names[1]]
        names.append(alias)
    if only is not None and only not in names:
        raise ValueError("Requested download is not a Linux release asset")
    check_hashes(folder, hashes, [only] if only is not None else [*names, MANIFEST])
    return [only] if only is not None else names


def check_signer(status, trusted):
    # GnuPG's documented VALIDSIG record ends with the primary fingerprint
    # for OpenPGP, even when a signing subkey made the signature.
    records = [line.split() for line in status.splitlines() if line.startswith(b"[GNUPG:] ")]
    valid = [row for row in records if row[1:2] == [b"VALIDSIG"]]
    results = {b"GOODSIG", b"BADSIG", b"ERRSIG", b"EXPSIG", b"EXPKEYSIG", b"REVKEYSIG"}
    if ([row[1] for row in records if len(row) > 1 and row[1] in results] != [b"GOODSIG"]
            or len(valid) != 1 or len(valid[0]) != 12 or valid[0][11] != trusted.encode("ascii")):
        raise ValueError("Expected one valid, unexpired signature from the trusted primary key")


def signed_message(folder, trusted_fingerprint, name):
    trusted = fingerprint(trusted_fingerprint)
    manifest = (folder / name).read_bytes()
    signature = folder / (name + ".asc")
    if not signature.is_file():
        raise FileNotFoundError(f"Missing {signature.name}")
    key = (folder / PUBLIC_KEY).read_bytes()
    # Only the independently supplied fingerprint can authorize a signer.
    # Keep untrusted keys, trust settings and network access out of the user's keyring.
    with TemporaryDirectory() as home:
        # Git for Windows bundles a POSIX GPG. Relative names work with both GPG builds.
        (Path(home) / signature.name).write_bytes(signature.read_bytes())
        command = [gpg_program(), "--no-options", "--homedir", ".", "--batch",
                   "--no-autostart", "--disable-dirmngr", "--no-auto-key-retrieve", "--no-auto-key-import"]
        subprocess.run(command + ["--import-options", "import-minimal", "--import"],
                       cwd=home, input=key, capture_output=True, check=True)
        # Debian 12 ships GnuPG 2.2, which predates --assert-signer.
        options = subprocess.check_output(command + ["--dump-options"], cwd=home).splitlines()
        if b"--assert-signer" in options:
            command += ["--assert-signer", trusted]
        result = subprocess.run(command + ["--status-fd", "1", "--verify", signature.name, "-"],
                                cwd=home, input=manifest, capture_output=True, check=True)
        check_signer(result.stdout, trusted)
    return manifest


def verify(folder, trusted_fingerprint, only=None, *, public_only=False):
    manifest = signed_message(folder, trusted_fingerprint, MANIFEST)
    return check_files(folder, manifest, only, public_only=public_only)


def verify_linux(folder, trusted_fingerprint, tag=None, only=None):
    manifest = signed_message(folder, trusted_fingerprint, LINUX_MANIFEST)
    return check_linux(folder, manifest, tag, only)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="Directory containing the checksums, signature and public key")
    parser.add_argument("--fingerprint", required=True, help="Independently confirmed primary key fingerprint")
    parser.add_argument("--linux", action="store_true", help="Verify the separate Linux manifest and downloads")
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument("--only", help="Check a single download by filename")
    selection.add_argument("--public-only", action="store_true", help="Check the standalone EXE and Windows ZIP")
    args = parser.parse_args()
    try:
        if args.linux:
            if args.public_only:
                parser.error("--public-only selects Windows downloads. Use --linux separately.")
            checked = verify_linux(args.folder, args.fingerprint, only=args.only)
        else:
            checked = verify(args.folder, args.fingerprint, args.only, public_only=args.public_only)
    except subprocess.CalledProcessError:
        parser.error("GPG verification failed. Check the key, fingerprint, signature and GnuPG version.")
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
    print("GPG signature and SHA-256 verified for", ", ".join(checked))
