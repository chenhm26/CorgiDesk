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
    raise FileNotFoundError("Install GnuPG with --assert-signer support to use release signatures")


def fingerprint(value):
    compact = "".join(value.split()).upper()
    if not re.fullmatch(r"[A-F0-9]{40}", compact):
        raise ValueError("Use the full 40-hex-digit primary fingerprint from a trusted channel")
    return compact


def check_files(folder, manifest, only=None, *, public_only=False):
    if only is not None and public_only:
        raise ValueError("Choose a single download or the public files")
    lines = manifest.decode("ascii").splitlines()
    hashes = {}
    for line in lines:
        match = re.fullmatch(r"([0-9a-f]{64})  (.+)", line)
        if not match or match[2] in hashes:
            raise ValueError("Invalid or duplicate checksum entry")
        hashes[match[2]] = match[1]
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
    for name in names:
        path = folder / name
        if path.is_symlink() or hashlib.sha256(path.read_bytes()).hexdigest() != hashes[name]:
            raise ValueError(f"SHA-256 mismatch or symbolic link: {name}")
    return names


def verify(folder, trusted_fingerprint, only=None, *, public_only=False):
    trusted = fingerprint(trusted_fingerprint)
    manifest = (folder / MANIFEST).read_bytes()
    signature = folder / SIGNATURE
    if not signature.is_file():
        raise FileNotFoundError(f"Missing {SIGNATURE}")
    key = (folder / PUBLIC_KEY).read_bytes()
    # Only the independently supplied fingerprint can authorize a signer.
    # Keep untrusted keys, trust settings and network access out of the user's keyring.
    with TemporaryDirectory() as home:
        # Git for Windows bundles a POSIX GPG. Relative names work with both GPG builds.
        (Path(home) / SIGNATURE).write_bytes(signature.read_bytes())
        command = [gpg_program(), "--no-options", "--homedir", ".", "--batch",
                   "--no-autostart", "--disable-dirmngr", "--no-auto-key-retrieve", "--no-auto-key-import"]
        subprocess.run(command + ["--import-options", "import-minimal", "--import"],
                       cwd=home, input=key, capture_output=True, check=True)
        result = subprocess.run(command + ["--assert-signer", trusted, "--status-fd", "1",
                                           "--verify", SIGNATURE, "-"],
                                cwd=home, input=manifest, capture_output=True, check=True)
        # Treat expired or revoked signatures as failures even if the math still checks out.
        statuses = [line.split()[1] for line in result.stdout.splitlines() if line.startswith(b"[GNUPG:] ")]
        if statuses.count(b"GOODSIG") != 1 or statuses.count(b"VALIDSIG") != 1:
            raise ValueError("Expected a single valid, unexpired release signature")
    return check_files(folder, manifest, only, public_only=public_only)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="Directory containing the checksums, signature and public key")
    parser.add_argument("--fingerprint", required=True, help="Independently confirmed primary key fingerprint")
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument("--only", help="Check a single download by filename instead of all four")
    selection.add_argument("--public-only", action="store_true", help="Check the standalone EXE and Windows ZIP")
    args = parser.parse_args()
    try:
        checked = verify(args.folder, args.fingerprint, args.only, public_only=args.public_only)
    except subprocess.CalledProcessError:
        parser.error("GPG verification failed. Check the key, fingerprint, signature and GnuPG --assert-signer support.")
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
    print("GPG signature and SHA-256 verified for", ", ".join(checked))
