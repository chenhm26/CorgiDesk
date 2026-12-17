"""Publish a verified CorgiDesk release before advancing the public homepage."""
import argparse
import io
import json
from pathlib import Path
import re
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
    links = [f"{URL}/releases/tag/{TAG}"]
    for kind in ("windows-x64", "source"):
        links.append(f"{URL}/releases/download/{TAG}/{package.TAG}-{kind}.zip")
    if any(f"]({link})" not in header for link in links):
        raise ValueError(f"{name} must link directly to the {TAG} downloads and release notes")


def signed_hashes(folder, fingerprint):
    names = verify_release.verify(folder, fingerprint)
    if f"{package.TAG}-repository.zip" not in names:
        raise ValueError(f"Signed package does not match {TAG}")
    names += [verify_release.MANIFEST, verify_release.SIGNATURE, verify_release.PUBLIC_KEY]
    return {name: "sha256:" + package.digest(folder / name) for name in names}


def check_bundle(folder, fingerprint, commit):
    hashes = signed_hashes(folder, fingerprint)
    snapshot = f"{package.TAG}-repository.zip"
    # Compare the entire proposed public tree with the signed, allowlisted snapshot.
    archive = subprocess.check_output(["git", "archive", "--format=zip", commit])
    files = set(package.source_files())
    with ZipFile(folder / snapshot) as signed, ZipFile(io.BytesIO(archive)) as public:
        if {name for name in public.namelist() if not name.endswith("/")} != files:
            raise ValueError("Public commit does not match the release file list")
        if set(signed.namelist()) != {f"{package.TAG}/{name}" for name in files}:
            raise ValueError("Unexpected files in signed snapshot")
        for name in files:
            if public.read(name) != signed.read(f"{package.TAG}/{name}"):
                raise ValueError(f"Public commit differs from signed snapshot at {name}")
        if public.read("VERSION").decode("ascii").strip() != package.VERSION:
            raise ValueError("Public commit version mismatch")
        for name in ("README.md", "README.en.md"):
            check_links(name, public.read(name).decode("utf-8"))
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
    for name in ("README.md", "README.en.md"):
        check_links(name, (package.ROOT / name).read_text(encoding="utf-8"))
    with TemporaryDirectory() as tmp:
        gh("release", "download", TAG, "--dir", tmp)
        check_release(release, signed_hashes(Path(tmp), fingerprint))
    print(f"Verified the public downloads for {TAG}")


def publish(folder, fingerprint, commit, notes):
    if not re.fullmatch("[0-9a-f]{40}", commit) or not notes.is_file():
        raise ValueError("Supply a full public commit SHA and a release notes file")
    if git("remote", "get-url", "--push", "--all", "origin") != URL + ".git":
        raise ValueError("Check the HTTPS push URL for origin")
    hashes = check_bundle(folder, fingerprint, commit)
    ref = "refs/tags/" + TAG
    branch = "refs/heads/main"
    refs = git("ls-remote", "--refs", "origin", branch, ref)
    heads = {name: sha for sha, name in (row.split() for row in refs.splitlines())}
    check_target(commit, git("show", "-s", "--format=%P", commit).split(), heads.get(branch), heads.get(ref))
    existing = json.loads(gh("release", "list", "--limit", "100", "--json", "tagName"))
    if ref not in heads:
        git("push", "--no-follow-tags", "origin", f"{commit}:{ref}")
    if not any(item["tagName"] == TAG for item in existing):
        gh("release", "create", TAG, "--draft", "--verify-tag", "--target", commit,
           "--title", f"CorgiDesk {TAG} · Windows x64", "--notes-file", str(notes),
           *(["--prerelease"] if BETA else []), *(str(folder / name) for name in hashes))
    publish_draft(hashes)
    check_online(fingerprint)
    if heads[branch] != commit:
        git("push", "--no-follow-tags", "origin", f"{commit}:{branch}")
    print(f"{URL}/releases/tag/{TAG}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["check", "publish"])
    parser.add_argument("--fingerprint", required=True)
    parser.add_argument("--folder", type=Path)
    parser.add_argument("--commit")
    parser.add_argument("--notes", type=Path)
    args = parser.parse_args()
    if args.action == "check":
        check_online(args.fingerprint)
    elif not (args.folder and args.commit and args.notes):
        parser.error("publish requires --folder, --commit and --notes")
    else:
        publish(args.folder.resolve(), args.fingerprint, args.commit, args.notes.resolve())
