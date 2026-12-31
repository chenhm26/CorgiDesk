"""Local packaging rehearsal with a disposable GPG home. Requires a Release build and GnuPG."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import package
import verify_release


def exercise(build, temp, gpg, env, linux_dir):
    # No private identity or PIN prompts. The throwaway key never leaves this temp directory.
    base = [str(gpg), "--no-options", "--batch"]
    subprocess.run(base + ["--pinentry-mode", "loopback", "--passphrase-fd", "0", "--quick-generate-key",
                           "CorgiDesk Release", "ed25519", "sign", "1d"],
                   input=b"\n", env=env, check=True)
    listing = subprocess.check_output(base + ["--with-colons", "--list-secret-keys"], env=env)
    fingerprint = next(line.split(":")[9] for line in listing.decode().splitlines() if line.startswith("fpr:"))

    def packaging(root, pin, source=ROOT):
        return [sys.executable, str(source / "tools/package.py"), str(build), "--output-root", str(root),
                "--gpg-fingerprint", pin, *(["--linux-dir", str(linux_dir)] if linux_dir else [])]

    target = temp / package.TAG
    wrong = "0" * 40
    failed = subprocess.run(packaging(temp, wrong), capture_output=True, env=env)
    assert failed.returncode != 0 and not target.exists(), "Missing key must stop packaging"
    subprocess.run(packaging(temp, fingerprint), env=env, check=True)
    assert (target / "CorgiDesk.exe").read_bytes() == (build / "CorgiDesk.exe").read_bytes()
    assert (target / verify_release.PUBLIC_KEY).read_bytes().startswith(b"-----BEGIN PGP PUBLIC KEY BLOCK-----")
    assert len(list(target.iterdir())) == (11 + bool(verify_release.catalog_alias(package.TAG)) if linux_dir else 7)

    def check(pin, success, *options):
        command = [sys.executable, str(ROOT / "tools/verify_release.py"), str(target), "--fingerprint", pin]
        result = subprocess.run(command + list(options), capture_output=True, env=env)
        assert (result.returncode == 0) == success, result.stderr

    check(fingerprint, True)
    check(wrong, False)
    if linux_dir:
        check(fingerprint, True, "--linux")
        check(wrong, False, "--linux")
        deb, app = verify_release.linux_files(package.TAG)
        alias = verify_release.catalog_alias(package.TAG)
        if alias:
            check(fingerprint, True, "--linux", "--only", alias)
        for name in filter(None, (deb, app, alias, verify_release.LINUX_MANIFEST, verify_release.LINUX_SIGNATURE)):
            file = target / name
            original = file.read_bytes()
            file.write_bytes(b"invalid")
            check(fingerprint, False, "--linux")
            if name == deb:
                check(fingerprint, True, "--linux", "--only", app)
            file.write_bytes(original)
        check(fingerprint, True, "--linux")

    # The public v0.14 download set has no extra source ZIP attachments.
    public = temp / "public-downloads"
    public.mkdir()
    for name in ("CorgiDesk.exe", package.TAG + "-windows-x64.zip", verify_release.MANIFEST,
                 verify_release.SIGNATURE, verify_release.PUBLIC_KEY):
        shutil.copyfile(target / name, public / name)
    command = [sys.executable, str(ROOT / "tools/verify_release.py"), str(public),
               "--fingerprint", fingerprint, "--public-only"]
    subprocess.run(command, env=env, check=True)
    (public / "CorgiDesk.exe").write_bytes(b"modified public executable")
    rejected_public = subprocess.run(command, env=env, capture_output=True)
    assert rejected_public.returncode != 0, "Changed public executable accepted"

    # Keep VERSION and the input EXE unchanged. Only change a disposable source copy.
    checkout = temp / "checkout"
    with ZipFile(target / (package.TAG + "-source.zip")) as source:
        source.extractall(checkout)
    project = checkout / package.TAG
    cmake = project / "CMakeLists.txt"
    original_project = cmake.read_bytes()
    rejected = temp / "rejected"
    cmake.write_bytes(original_project + b'\nmessage(FATAL_ERROR "unbuildable source fixture")\n')
    bad = subprocess.run(packaging(rejected, fingerprint, project), env=env, capture_output=True)
    assert bad.returncode != 0 and b"unbuildable source fixture" in bad.stderr, "Unbuildable source accepted"
    assert not (rejected / package.TAG).exists()

    # A buildable but different EXE must fail just as early, before either signature.
    cmake.write_bytes(original_project)
    with (project / "PRIVACY.md").open("ab") as notice:
        notice.write(b"\nDifferent embedded notice for packaging test.\n")
    bad = subprocess.run(packaging(rejected, fingerprint, project), env=env, capture_output=True)
    assert bad.returncode != 0 and b"outdated embedded PRIVACY.md" in bad.stderr, "Stale notice accepted"
    assert not (rejected / package.TAG).exists()
    shutil.copyfile(ROOT / "PRIVACY.md", project / "PRIVACY.md")
    with (project / "assets/connected.wav").open("ab") as sound:
        sound.write(b"changed embedded resource")
    bad = subprocess.run(packaging(rejected, fingerprint, project), env=env, capture_output=True)
    assert bad.returncode != 0 and b"does not match" in bad.stderr, "Stale executable accepted"
    assert not (rejected / package.TAG).exists()

    # A second, private identity on the same primary key must never get distributed.
    extra = "Private test <user" + "@example.invalid>"
    subprocess.run(base + ["--pinentry-mode", "loopback", "--passphrase-fd", "0",
                           "--quick-add-uid", fingerprint, extra], input=b"\n", env=env, check=True)
    other = temp / "extra-identity"
    failed = subprocess.run(packaging(other, fingerprint), capture_output=True, env=env)
    assert failed.returncode != 0 and not (other / package.TAG).exists(), "Additional identity was accepted"
    assert b"CorgiDesk Release" in failed.stderr and b"@example.invalid" not in failed.stderr

    signature = target / verify_release.SIGNATURE
    original = signature.read_bytes()
    signature.write_bytes(b"invalid signature")
    check(fingerprint, False)
    signature.write_bytes(original)
    exe = target / "CorgiDesk.exe"
    exe.write_bytes(b"modified")
    check(fingerprint, False)
    check(fingerprint, True, "--only", package.TAG + "-windows-x64.zip")
    exe.unlink()
    check(fingerprint, False)
    manifest = target / verify_release.MANIFEST
    # Keep the ZIP checksum valid, change a different entry in the same signed document.
    manifest.write_bytes(b"0" * 64 + manifest.read_bytes()[64:])
    check(fingerprint, False, "--only", package.TAG + "-windows-x64.zip")


def main(build, linux_dir):
    if package.LINUX_RELEASE and not linux_dir:
        raise ValueError("Supply the tested Linux package directory as the second argument")
    gpg = Path(verify_release.gpg_program())
    gpgconf = gpg.with_name("gpgconf" + gpg.suffix)
    if not gpgconf.is_file():
        raise FileNotFoundError("The test requires gpgconf next to gpg")
    with tempfile.TemporaryDirectory() as folder:
        temp = Path(folder)
        home = temp / "gnupg"
        home.mkdir(mode=0o700)
        cygpath = gpg.with_name("cygpath.exe")
        location = str(home)
        if cygpath.is_file():
            location = subprocess.check_output([str(cygpath), "-u", location], text=True).strip()
        env = dict(os.environ, GNUPGHOME=location)
        try:
            exercise(build, temp, gpg, env, linux_dir)
        finally:
            subprocess.run([str(gpgconf), "--homedir", location, "--kill", "gpg-agent"], env=env, check=True)
    print("GPG release checks passed. Disposable keys and archives removed.")


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else None)
