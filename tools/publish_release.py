"""Publish a verified CorgiDesk release before advancing the public homepage."""
import argparse
import io
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory
from zipfile import ZipFile

if __package__:
    from . import package, verify_release
else:
    import package
    import verify_release


REPO = "chenhm26/CorgiDesk"
URL = "https://github.com/" + REPO
TAG = "v" + package.VERSION
BETA = "-beta." in TAG


def git(*args):
    return subprocess.check_output(["git", *args], encoding="utf-8").strip()


def gh(*args):
    return subprocess.check_output(["gh", *args, "--repo", REPO], encoding="utf-8")


def check_links(name, text):
    header = text.partition("<details")[0].partition("\n## ")[0]
    links = [f"{URL}/releases/tag/{TAG}",
             f"{URL}/releases/download/{TAG}/{package.TAG}-windows-x64.zip"]
    if package.LINUX_RELEASE:
        links.extend(f"{URL}/releases/download/{TAG}/{asset}" for asset in verify_release.linux_files(package.TAG))
    if any(f"]({link})" not in header for link in links):
        raise ValueError(f"{name} must link directly to all {TAG} packages and release notes")
    if package.BINARY_RELEASE and ("-source.zip" in text or "-repository.zip" in text):
        raise ValueError(f"{name} must not link to source archives")


def signed_hashes(folder, fingerprint):
    names = verify_release.verify(folder, fingerprint, public_only=package.BINARY_RELEASE)
    if f"{package.TAG}-windows-x64.zip" not in names:
        raise ValueError(f"Signed package does not match {TAG}")
    names += [verify_release.MANIFEST, verify_release.SIGNATURE, verify_release.PUBLIC_KEY]
    if package.LINUX_RELEASE:
        names += verify_release.verify_linux(folder, fingerprint, package.TAG)
        names += [verify_release.LINUX_MANIFEST, verify_release.LINUX_SIGNATURE]
    return {name: "sha256:" + package.digest(folder / name) for name in names}


def check_bundle(folder, fingerprint, commit):
    hashes = signed_hashes(folder, fingerprint)
    snapshot = f"{package.TAG}-repository.zip"
    # Bind the entire public tree to the signed snapshot, including when that ZIP stays local.
    archive = subprocess.check_output(["git", "archive", "--format=zip", commit])
    files = set(package.source_files())
    with ZipFile(io.BytesIO(archive)) as public:
        if {name for name in public.namelist() if not name.endswith("/")} != files:
            raise ValueError("Public commit does not match the release file list")
        if package.BINARY_RELEASE:
            with TemporaryDirectory() as temporary:
                rebuilt = Path(temporary)
                (rebuilt / snapshot).write_bytes(package.repository_bytes((name, public.read(name)) for name in files))
                for name in (verify_release.MANIFEST, verify_release.SIGNATURE, verify_release.PUBLIC_KEY):
                    shutil.copyfile(folder / name, rebuilt / name)
                verify_release.verify(rebuilt, fingerprint, snapshot)
        else:
            with ZipFile(folder / snapshot) as signed:
                if set(signed.namelist()) != {f"{package.TAG}/{name}" for name in files}:
                    raise ValueError("Unexpected files in signed snapshot")
                for name in files:
                    if public.read(name) != signed.read(f"{package.TAG}/{name}"):
                        raise ValueError(f"Public commit differs from signed snapshot at {name}")
        if public.read("VERSION").decode("ascii").strip() != package.VERSION:
            raise ValueError("Public commit version mismatch")
        for name in package.READMES:
            check_links(name, public.read(name).decode("utf-8"))
    with ZipFile(folder / f"{package.TAG}-windows-x64.zip") as portable:
        if (portable.read("CorgiDesk.exe") != (folder / "CorgiDesk.exe").read_bytes()
                or portable.read("VERSION").decode("ascii").strip() != package.VERSION):
            raise ValueError("The portable package does not match the standalone EXE and version")
    return hashes


def check_target(commit, parents, main, tag):
    if not main or (main != commit and parents != [main]):
        raise ValueError("Expected a single public commit on top of origin/main")
    if tag and tag != commit:
        raise ValueError(f"Remote tag {TAG} already points to another commit")


def view():
    return json.loads(gh("release", "view", TAG, "--json", "tagName,isDraft,isPrerelease,assets"))


def check_release(release, hashes):
    if release["tagName"] != TAG or release["isPrerelease"] != BETA:
        raise ValueError("Wrong release version or prerelease status")
    assets = release["assets"]
    uploaded = {a["name"]: a.get("digest") for a in assets if a["state"] == "uploaded"}
    if len(assets) != len(hashes) or uploaded != hashes:
        raise ValueError("Release assets are incomplete or differ from the verified files")


def publish_draft(hashes):
    release = view()
    check_release(release, hashes)
    if release["isDraft"]:
        gh("release", "edit", TAG, "--draft=false")
        release = view()
        check_release(release, hashes)
        if release["isDraft"]:
            raise ValueError("Release is still a draft")


def check_online(fingerprint):
    release = view()
    if release["isDraft"]:
        raise ValueError(f"{TAG} is still a draft")
    for name in package.READMES:
        check_links(name, (package.ROOT / name).read_text(encoding="utf-8"))
    with TemporaryDirectory() as tmp:
        gh("release", "download", TAG, "--dir", tmp)
        hashes = signed_hashes(Path(tmp), fingerprint)
        check_release(release, hashes)
    print(f"Verified the public downloads for {TAG}")
    return hashes


def remote_refs():
    tag = "refs/tags/" + TAG
    refs = git("ls-remote", "--refs", URL + ".git", "refs/heads/main", tag)
    heads = {name: sha for sha, name in (row.split() for row in refs.splitlines())}
    return heads.get("refs/heads/main"), heads.get(tag)


def check_remote_tag(commit):
    main, tag = remote_refs()
    if not tag:
        raise ValueError(f"Missing remote tag {TAG}")
    check_target(commit, git("show", "-s", "--format=%P", commit).split(), main, tag)
    return main


def publish(folder, fingerprint, commit, notes):
    """Stage on the signing machine. Only the successful tag job can go live."""
    if not re.fullmatch("[0-9a-f]{40}", commit) or not notes.is_file():
        raise ValueError("Supply a full public commit SHA and a release notes file")
    if git("remote", "get-url", "--push", "--all", "origin") != URL + ".git":
        raise ValueError("Check the HTTPS push URL for origin")
    hashes = check_bundle(folder, fingerprint, commit)
    main, tag = remote_refs()
    check_target(commit, git("show", "-s", "--format=%P", commit).split(), main, tag)
    if git("diff", "--name-only", main, commit, "--", ".github/workflows", "tools"):
        raise ValueError("Review and merge workflow and tool changes to main before tagging")
    existing = json.loads(gh("release", "list", "--limit", "100", "--json", "tagName"))
    if not tag:
        git("push", "--no-follow-tags", "origin", f"{commit}:refs/tags/{TAG}")
    if not any(item["tagName"] == TAG for item in existing):
        platforms = "Windows x64 & Linux x86_64" if package.LINUX_RELEASE else "Windows x64"
        alias = verify_release.catalog_alias(package.TAG) if package.LINUX_RELEASE else None
        gh("release", "create", TAG, "--draft", "--verify-tag", "--target", commit,
           "--title", f"CorgiDesk {TAG} · {platforms}", "--notes-file", str(notes),
           *(["--prerelease"] if BETA else []), *(str(folder / name) for name in hashes if name != alias))
        # The catalog prefers the last upload when only the Linux token differs.
        # Serialize it after gh's parallel uploads. Never overwrite an existing asset.
        if alias:
            gh("release", "upload", TAG, str(folder / alias))
    release = view()
    check_release(release, hashes)
    if release["isDraft"]:
        print(f"Signed draft staged. Check the Windows x64 run for {TAG} at {URL}/actions")
    else:
        print(f"Existing release verified: {URL}/releases/tag/{TAG}")


def advance_main(commit):
    # The API rejects non-fast-forward updates even if main moved during verification.
    subprocess.run(["gh", "api", "--method", "PATCH", f"repos/{REPO}/git/refs/heads/main",
                    "-f", f"sha={commit}", "-F", "force=false", "--silent"], check=True)


def finish(fingerprint, env):
    """Publish the exact signed draft tested by a version-tag push."""
    commit = env.get("GITHUB_SHA", "")
    if (env.get("GITHUB_REPOSITORY") != REPO or env.get("GITHUB_EVENT_NAME") != "push"
            or env.get("GITHUB_REF") != "refs/tags/" + TAG or not re.fullmatch("[0-9a-f]{40}", commit)
            or git("rev-parse", "HEAD") != commit):
        raise ValueError(f"Expected a push of {REPO} tag {TAG} at the tested commit")
    check_remote_tag(commit)
    with TemporaryDirectory() as tmp:
        gh("release", "download", TAG, "--dir", tmp)
        hashes = check_bundle(Path(tmp), fingerprint, commit)
    check_remote_tag(commit)
    publish_draft(hashes)
    if check_online(fingerprint) != hashes:
        raise ValueError("Public downloads differ from the verified draft")
    if check_remote_tag(commit) != commit:
        advance_main(commit)
    print(f"{URL}/releases/tag/{TAG}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["check", "publish", "finish"])
    parser.add_argument("--fingerprint", required=True)
    inputs = parser.add_mutually_exclusive_group()
    inputs.add_argument("--folder", type=Path)
    inputs.add_argument("--build", type=Path, help="Rebuild and GPG-sign a local Release build before staging")
    parser.add_argument("--linux-dir", type=Path, help="Tested Linux artifacts for --build")
    parser.add_argument("--commit")
    parser.add_argument("--notes", type=Path)
    args = parser.parse_args()
    if args.action == "check":
        check_online(args.fingerprint)
    elif args.action == "finish":
        finish(args.fingerprint, os.environ)
    elif not ((args.folder or args.build) and args.commit and args.notes and args.notes.is_file()):
        parser.error("publish requires --build or --folder, --commit and --notes")
    else:
        if args.build:
            if git("rev-parse", "HEAD") != args.commit or git("status", "--porcelain"):
                parser.error("Sign only a clean checkout of the reviewed public commit")
            output = package.ROOT / "dist" / "approved"
            package.bundle(args.build.resolve(), output, gpg_fingerprint=args.fingerprint, linux_dir=args.linux_dir)
            args.folder = output / package.TAG
        publish(args.folder.resolve(), args.fingerprint, args.commit, args.notes.resolve())
