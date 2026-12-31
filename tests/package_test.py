"""Release checks run on synthetic files. Never write to the user's dist folder."""
from contextlib import contextmanager
import hashlib
import io
import importlib.util
import json
from pathlib import Path
import re
import subprocess
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import DEFAULT, patch
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import package
import publish_release
import check_dependencies
import verify_release


class VerifyReleaseTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.names = ["CorgiDesk.exe"] + [f"{package.TAG}-{kind}.zip"
                                         for kind in ("windows-x64", "source", "repository")]
        lines = []
        for name in self.names:
            data = name.encode("ascii")
            (self.root / name).write_bytes(data)
            lines.append(f"{hashlib.sha256(data).hexdigest()}  {name}\r\n")
        self.sums = "".join(lines).encode("ascii")

    def test_complete_set_and_single_download(self):
        self.assertEqual(list(verify_release.check_files(self.root, self.sums)), self.names)
        (self.root / self.names[0]).unlink()
        self.assertEqual(list(verify_release.check_files(self.root, self.sums, self.names[1])), self.names[1:2])
        with self.assertRaises(FileNotFoundError):
            verify_release.check_files(self.root, self.sums)

    def test_missing_signature_never_falls_back_to_checksums(self):
        (self.root / "SHA256SUMS.txt").write_bytes(self.sums)
        with self.assertRaises(FileNotFoundError):
            verify_release.verify(self.root, "A" * 40)

    def test_rejects_changed_or_unlisted_download(self):
        (self.root / self.names[0]).write_bytes(b"edited")
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            verify_release.check_files(self.root, self.sums)
        with self.assertRaises(ValueError):
            verify_release.check_files(self.root, self.sums, "other.exe")

    def test_rejects_ambiguous_or_unsafe_manifest(self):
        exe = b"CorgiDesk.exe"
        for invalid in (b"", self.sums + self.sums, self.sums.split(b"\n", 1)[1],
                        self.sums.replace(exe, b"../" + exe), self.sums.replace(exe, b"C:\\file"),
                        self.sums.replace(package.TAG.encode(), b"CorgiDesk-v0.0.1", 1),
                        self.sums.replace(b"-source.zip", b"-repository.zip")):
            with self.subTest(data=invalid[:8]), self.assertRaises(ValueError):
                verify_release.check_files(self.root, invalid)

    def test_signature_status_requires_the_trusted_primary_key(self):
        primary = "A" * 40
        signing_subkey = "B" * 40
        rows = (f"[GNUPG:] GOODSIG {signing_subkey[-16:]} CorgiDesk Release\n"
                f"[GNUPG:] VALIDSIG {signing_subkey} 2026-01-01 1767225600 0 4 0 22 8 00 {primary}\n").encode()
        verify_release.check_signer(rows, primary)
        for status in (rows + rows, rows.replace(b"GOODSIG", b"EXPKEYSIG"), rows.replace(b"VALIDSIG", b"ERRSIG"),
                       rows.replace(primary.encode(), signing_subkey.encode()), rows.split(primary.encode())[0]):
            with self.subTest(status=status), self.assertRaises(ValueError):
                verify_release.check_signer(status, primary)

    def test_missing_or_extra_signature_result_is_rejected(self):
        primary = "A" * 40
        rows = (f"[GNUPG:] GOODSIG {primary[-16:]} CorgiDesk Release\n"
                f"[GNUPG:] VALIDSIG {primary} 2026-01-01 1767225600 0 4 0 22 8 00 {primary}\n").encode()
        for other in (b"BADSIG", b"ERRSIG", b"REVKEYSIG", b"EXPSIG", b"EXPKEYSIG"):
            with self.subTest(status=other), self.assertRaises(ValueError):
                verify_release.check_signer(rows + b"[GNUPG:] " + other + b" invalid\n", primary)



    def test_pin_requires_a_full_fingerprint(self):
        self.assertEqual(verify_release.fingerprint("ab " * 20), "AB" * 20)
        for value in ("", "A" * 16, "F" * 39, "z" * 40, "--help"):
            with self.assertRaises(ValueError):
                verify_release.fingerprint(value)

    def test_public_files_still_require_a_complete_unambiguous_manifest(self):
        for name in self.names[2:]:
            (self.root / name).unlink()
        self.assertEqual(verify_release.check_files(self.root, self.sums, public_only=True), self.names[:2])
        with self.assertRaises(ValueError):
            verify_release.check_files(self.root, self.sums + self.sums, public_only=True)
        with self.assertRaises(ValueError):
            verify_release.check_files(self.root, self.sums, self.names[0], public_only=True)

    def test_tools_can_check_the_existing_public_release_before_v014_is_published(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "tools").mkdir()
            (root / "VERSION").write_text("0.13.0-beta.1\n", encoding="ascii")
            script = root / "tools/package.py"
            script.write_bytes((ROOT / "tools/package.py").read_bytes())
            spec = importlib.util.spec_from_file_location("legacy_package", script)
            legacy = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(legacy)
            self.assertEqual(legacy.READMES, ("README.md", "README.en.md"))
            self.assertNotIn("USER_GUIDE.md", legacy.COMMON)


class LinuxReleaseTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.linux = self.root / "linux"
        self.linux.mkdir()
        self.prefix = f"{package.TAG}-linux-x86_64"
        self.names = [self.prefix + suffix for suffix in (".deb", ".AppImage")]
        self.alias = verify_release.catalog_alias(package.TAG)
        self.downloads = self.names + ([self.alias] if self.alias else [])
        self.source = {"VERSION": package.VERSION.encode(), "src/example.cpp": b"// example\n"}
        (self.root / (package.TAG + "-repository.zip")).write_bytes(package.repository_bytes(self.source.items()))
        (self.root / "SHA256SUMS.txt").write_bytes(b"Windows manifest\r\n")
        for name in self.names:
            (self.linux / name).write_bytes(name.encode())
        self.write_archive(self.source)

    def write_archive(self, contents):
        with tarfile.open(self.linux / (self.prefix + "-source.tar.gz"), "w:gz") as archive:
            for name, data in contents.items():
                item = tarfile.TarInfo(self.prefix + "/" + name)
                item.size = len(data)
                archive.addfile(item, io.BytesIO(data))
        sums = "".join(f"{package.digest(p)}  {p.name}\n" for p in self.linux.iterdir() if p.name != "SHA256SUMS")
        (self.linux / "SHA256SUMS").write_bytes(sums.encode())

    def test_linux_assets_required_from_first_binary_preview(self):
        for version, required in (("0.13.0", False), ("0.14.0-beta.9", False),
                                  ("0.14.0-beta.32", True), ("0.14.0", True), ("0.15.0-beta.1", True)):
            with self.subTest(version=version):
                self.assertEqual(package.linux_release(version), required)

    def test_linux_stage_keeps_the_windows_updater_manifest_intact(self):
        package.stage_linux(self.root, self.linux)
        self.assertEqual((self.root / "SHA256SUMS.txt").read_bytes(), b"Windows manifest\r\n")
        sums = (self.root / "SHA256SUMS-linux.txt").read_bytes()
        self.assertEqual(verify_release.check_linux(self.root, sums, package.TAG), self.downloads)

    def test_linux_requires_the_same_release_sources(self):
        for other in ({"VERSION": b"previous"}, dict(self.source, extra=b"unexpected")):
            self.write_archive(other)
            with self.assertRaisesRegex(ValueError, "snapshot"):
                package.stage_linux(self.root, self.linux)

    def test_damaged_linux_artifacts_cannot_be_signed(self):
        (self.linux / self.names[0]).write_bytes(b"damaged")
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            package.stage_linux(self.root, self.linux)

    def test_every_package_and_the_windows_manifest_are_bound(self):
        package.stage_linux(self.root, self.linux)
        sums = (self.root / "SHA256SUMS-linux.txt").read_bytes()
        for name in self.names + ["SHA256SUMS.txt"]:
            file = self.root / name
            original = file.read_bytes()
            file.write_bytes(b"changed")
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, "SHA-256"):
                verify_release.check_linux(self.root, sums, package.TAG)
            file.write_bytes(original)

    def test_linux_rejects_wrong_versions_duplicates_and_missing_entries(self):
        package.stage_linux(self.root, self.linux)
        sums = (self.root / "SHA256SUMS-linux.txt").read_bytes()
        for invalid in (sums + sums, b"".join(reversed(sums.splitlines(True))),
                        sums.partition(b"\n")[2], sums.replace(b".deb", b".rpm"),
                        sums.replace(package.TAG.encode(), b"CorgiDesk-v0.1.0")):
            with self.assertRaises(ValueError):
                verify_release.check_linux(self.root, invalid, package.TAG)

    def test_linux_requires_its_own_signature(self):
        package.stage_linux(self.root, self.linux)
        (self.root / "SHA256SUMS.txt.asc").write_bytes(b"only Windows")
        with self.assertRaisesRegex(FileNotFoundError, "SHA256SUMS-linux"):
            verify_release.verify_linux(self.root, "A" * 40, package.TAG)

    def test_single_linux_download_does_not_require_other_binaries(self):
        package.stage_linux(self.root, self.linux)
        sums = (self.root / "SHA256SUMS-linux.txt").read_bytes()
        (self.root / self.names[1]).unlink()
        (self.root / "SHA256SUMS.txt").unlink()
        self.assertEqual(verify_release.check_linux(self.root, sums, None, self.names[0]), self.names[:1])
        with self.assertRaises(ValueError):
            verify_release.check_linux(self.root, sums, None, "../" + self.names[0])

    def test_linux_manifest_matches_legacy_client_line_endings(self):
        package.stage_linux(self.root, self.linux)
        data = (self.root / verify_release.LINUX_MANIFEST).read_bytes().replace(b"\r\n", b"\n")
        self.assertEqual(verify_release.check_linux(self.root, data.replace(b"\n", b"\r\n")), self.downloads)
        for broken in (data.rstrip(b"\n"), data.replace(b"\n", b"\r"), data.replace(b"\n", b"\v", 1)):
            with self.subTest(broken=broken), self.assertRaises(ValueError):
                verify_release.check_linux(self.root, broken)

    def test_catalog_name_is_a_strict_alias_not_a_fourth_signed_line(self):
        for version in ("0.14.0-beta.32", "0.14.0-beta.33"):
            self.assertIsNone(verify_release.catalog_alias("CorgiDesk-v" + version))
        tag = "CorgiDesk-v0.14.0-beta.34"
        alias = tag + "-x86_64.AppImage"
        self.assertEqual(verify_release.catalog_alias(tag), alias)
        names = verify_release.linux_files(tag)
        for name in names:
            (self.root / name).write_bytes(name.encode())
        (self.root / alias).write_bytes(names[1].encode())
        sums = "".join(f"{package.digest(self.root / n)}  {n}\n" for n in names + ["SHA256SUMS.txt"]).encode()
        self.assertEqual(verify_release.check_linux(self.root, sums, tag), names + [alias])
        self.assertEqual(verify_release.check_linux(self.root, sums, only=alias), [alias])
        with self.assertRaises(ValueError):
            verify_release.check_linux(self.root, sums + b"0" * 64 + b"  " + alias.encode() + b"\n")
        for bad in ("../" + alias, alias.lower(), alias.replace(".34-", ".35-")):
            with self.assertRaises(ValueError):
                verify_release.check_linux(self.root, sums, only=bad)
        (self.root / alias).write_bytes(b"different")
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            verify_release.check_linux(self.root, sums, only=alias)
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            verify_release.check_linux(self.root, sums)
        self.assertEqual(verify_release.check_linux(self.root, sums, only=names[1]), names[1:])

    def test_publication_requires_all_downloads_for_the_preview(self):
        package.stage_linux(self.root, self.linux)
        windows = ["CorgiDesk.exe", package.TAG + "-windows-x64.zip"]
        for name in windows + ["CorgiDesk-release-key.asc", "SHA256SUMS.txt.asc", "SHA256SUMS-linux.txt.asc"]:
            (self.root / name).write_bytes(b"fixture")
        with patch.object(package, "LINUX_RELEASE", True), patch.object(verify_release, "verify", return_value=windows), \
                patch.object(verify_release, "signed_message", return_value=(self.root / "SHA256SUMS-linux.txt").read_bytes()):
            hashes = publish_release.signed_hashes(self.root, "A" * 40)
            self.assertEqual(len(hashes), 9 + bool(self.alias))
            self.assertTrue(set(self.downloads) <= set(hashes))
            (self.root / self.names[1]).unlink()
            with self.assertRaises(FileNotFoundError):
                publish_release.signed_hashes(self.root, "A" * 40)

    def test_public_homepages_must_link_both_linux_packages(self):
        base = publish_release.URL + "/releases"
        tag = publish_release.TAG
        header = f"[Notes]({base}/tag/{tag}) [ZIP]({base}/download/{tag}/{package.TAG}-windows-x64.zip)"
        with patch.object(package, "LINUX_RELEASE", True):
            for name in self.names:
                with self.assertRaisesRegex(ValueError, "README"):
                    publish_release.check_links("README.md", header)
                header += f" [Linux]({base}/download/{tag}/{name})"
            publish_release.check_links("README.md", header)



class PublicationTests(unittest.TestCase):
    def setUp(self):
        self.names = ["CorgiDesk.exe", "SHA256SUMS.txt", "SHA256SUMS.txt.asc", "CorgiDesk-release-key.asc"]
        self.names += [f"{package.TAG}-{kind}.zip" for kind in ("source", "repository", "windows-x64")]
        self.hashes = {name: "sha256:" + hashlib.sha256(name.encode()).hexdigest() for name in self.names}

    def release(self, draft):
        return dict(tagName="v" + package.VERSION, isDraft=draft, isPrerelease="-beta." in package.VERSION,
                    assets=[dict(name=k, state="uploaded", digest=v) for k, v in self.hashes.items()])

    def test_wrong_release_cannot_be_published(self):
        release = self.release(True)
        release["tagName"] = "v0.0.0"
        with self.assertRaisesRegex(ValueError, "version"):
            publish_release.check_release(release, self.hashes)

    def test_incomplete_draft_cannot_be_published(self):
        release = self.release(True)
        release["assets"].pop()
        with self.assertRaisesRegex(ValueError, "assets"):
            publish_release.check_release(release, self.hashes)

    def test_wrong_digest_cannot_be_published(self):
        release = self.release(True)
        release["assets"][0]["digest"] = "sha256:" + "0" * 64
        with self.assertRaisesRegex(ValueError, "assets"):
            publish_release.check_release(release, self.hashes)

    def test_draft_is_checked_before_publication_and_again_afterwards(self):
        with patch.object(publish_release, "view", side_effect=[self.release(True), self.release(False)]) as view, \
                patch.object(publish_release, "gh") as gh:
            publish_release.publish_draft(self.hashes)
            self.assertEqual(view.call_count, 2)
            gh.assert_called_once_with("release", "edit", "v" + package.VERSION, "--draft=false")

    def test_draft_still_private_stops_homepage_update(self):
        with patch.object(publish_release, "view", return_value=self.release(True)), \
                patch.object(publish_release, "gh"), self.assertRaisesRegex(ValueError, "draft"):
            publish_release.publish_draft(self.hashes)

    def test_existing_verified_publication_is_not_modified(self):
        with patch.object(publish_release, "view", return_value=self.release(False)), \
                patch.object(publish_release, "gh") as gh:
            publish_release.publish_draft(self.hashes)
            gh.assert_not_called()

    def test_preserve_unrelated_history_and_existing_tags(self):
        for main, tag in (("unrelated", None), ("parent", "another")):
            with self.subTest(main=main, tag=tag), self.assertRaises(ValueError):
                publish_release.check_target("new", ["parent"], main, tag)
        with self.assertRaises(ValueError):
            publish_release.check_target("new", ["parent", "private"], "parent", None)

    def test_downloads_match_version_before_release(self):
        with self.assertRaisesRegex(ValueError, "README"):
            publish_release.check_links("README.md", "no download yet")

    @patch.object(package, "LINUX_RELEASE", False)
    def test_legacy_portable_download_and_notes_must_be_visible(self):
        base = publish_release.URL + "/releases"
        tag = publish_release.TAG
        download = f"[Download]({base}/download/{tag}/{package.TAG}-windows-x64.zip)"
        notes = f"[Release]({base}/tag/{tag})"
        header = f"{download} · {notes}"
        publish_release.check_links("README.md", header)
        for text in (notes, download, "<details>" + header, notes + "\n## More\n" + download,
                     header + "\n## More\n" + download.replace("-windows-x64.zip", "-source.zip")):
            with self.subTest(text=text), self.assertRaisesRegex(ValueError, "README"):
                publish_release.check_links("README.md", text)

    def test_online_check_downloads_exact_version_and_verifies_the_signed_files(self):
        with patch.object(publish_release, "view", return_value=self.release(False)), \
                patch.object(publish_release, "gh") as gh, \
                patch.object(publish_release, "check_links") as links, \
                patch.object(publish_release, "signed_hashes", return_value=self.hashes) as verify:
            publish_release.check_online("A" * 40)
            self.assertEqual([c.args[0] for c in links.call_args_list], ["README.md", "README.zh-CN.md"])
            folder, trusted = verify.call_args.args
            self.assertEqual(trusted, "A" * 40)
            gh.assert_called_once_with("release", "download", "v" + package.VERSION, "--dir", str(folder))

    def test_upload_failure_does_not_advance_main(self):
        def git(*args):
            return {"remote": publish_release.URL + ".git", "ls-remote": "base\trefs/heads/main",
                    "show": "base", "diff": "", "push": ""}[args[0]]

        with patch.object(publish_release, "git", side_effect=git) as command, \
                patch.object(publish_release, "check_bundle", return_value=self.hashes), \
                patch.object(publish_release, "gh", side_effect=["[]", RuntimeError("upload failed")]), \
                self.assertRaisesRegex(RuntimeError, "upload failed"):
            publish_release.publish(ROOT, "B" * 40, "a" * 40, ROOT / "CHANGELOG.md")
        pushes = [call.args[-1] for call in command.call_args_list if call.args[0] == "push"]
        self.assertEqual(pushes, ["a" * 40 + ":refs/tags/v" + package.VERSION])

    @patch.object(package, "LINUX_RELEASE", False)
    def test_local_publish_only_stages_a_signed_draft(self):
        commit = "a" * 40
        replies = {"remote": publish_release.URL + ".git", "ls-remote": "base\trefs/heads/main",
                   "show": "base", "diff": "", "push": ""}
        with patch.object(publish_release, "git", side_effect=lambda *args: replies[args[0]]) as git, \
                patch.object(publish_release, "check_bundle", return_value=self.hashes), \
                patch.object(publish_release, "view", return_value=self.release(True)), \
                patch.object(publish_release, "gh", side_effect=["[]", ""]) as gh:
            publish_release.publish(ROOT, "B" * 40, commit, ROOT / "CHANGELOG.md")
        pushes = [call.args[-1] for call in git.call_args_list if call.args[0] == "push"]
        self.assertEqual(pushes, [commit + ":refs/tags/" + publish_release.TAG])
        self.assertIn("--draft", gh.call_args.args)
        self.assertIn("--verify-tag", gh.call_args.args)

    def test_catalog_alias_is_staged_last_and_only_in_the_draft(self):
        replies = {"remote": publish_release.URL + ".git", "ls-remote": "base\trefs/heads/main",
                   "show": "base", "diff": "", "push": ""}
        tag = "CorgiDesk-v0.14.0-beta.34"
        alias = verify_release.catalog_alias(tag)
        legacy = verify_release.linux_files(tag)[1]
        self.hashes[alias] = self.hashes[legacy] = "sha256:" + "a" * 64
        with patch.object(package, "LINUX_RELEASE", True), patch.object(package, "TAG", tag), \
                patch.object(publish_release, "git", side_effect=lambda *args: replies[args[0]]), \
                patch.object(publish_release, "check_bundle", return_value=self.hashes), \
                patch.object(publish_release, "view", return_value=self.release(True)), \
                patch.object(publish_release, "gh", side_effect=["[]", "", ""]) as gh:
            publish_release.publish(ROOT, "B" * 40, "a" * 40, ROOT / "CHANGELOG.md")
        create, upload = [call.args for call in gh.call_args_list[1:]]
        self.assertIn("--draft", create)
        self.assertIn(str(ROOT / legacy), create)
        self.assertNotIn(str(ROOT / alias), create)
        self.assertEqual(upload, ("release", "upload", publish_release.TAG, str(ROOT / alias)))

    def test_unreviewed_release_code_stops_before_tag_push(self):
        replies = {"remote": publish_release.URL + ".git", "ls-remote": "base\trefs/heads/main",
                   "show": "base", "diff": ".github/workflows/windows.yml"}
        with patch.object(publish_release, "git", side_effect=lambda *args: replies[args[0]]), \
                patch.object(publish_release, "check_bundle", return_value=self.hashes), \
                patch.object(publish_release, "gh") as gh, self.assertRaisesRegex(ValueError, "main"):
            publish_release.publish(ROOT, "B" * 40, "a" * 40, ROOT / "CHANGELOG.md")
        gh.assert_not_called()

    def tag_event(self):
        return dict(GITHUB_EVENT_NAME="push", GITHUB_REPOSITORY=publish_release.REPO,
                    GITHUB_REF="refs/tags/" + publish_release.TAG, GITHUB_SHA="a" * 40)

    def test_only_the_tested_release_tag_can_publish(self):
        for change in (dict(GITHUB_EVENT_NAME="pull_request"), dict(GITHUB_EVENT_NAME="workflow_dispatch"),
                       dict(GITHUB_REPOSITORY="fork/test"), dict(GITHUB_REF="refs/heads/main"),
                       dict(GITHUB_REF="refs/tags/v0.0.0"), dict(GITHUB_SHA="b" * 40)):
            with self.subTest(change=change), patch.object(publish_release, "git", return_value="a" * 40), \
                    patch.object(publish_release, "gh") as gh, self.assertRaises(ValueError):
                publish_release.finish("A" * 40, {**self.tag_event(), **change})
            gh.assert_not_called()

    def test_deleted_moved_and_stale_tags_stop_publication(self):
        for main, tag in (("base", None), ("base", "different"), ("newer", "a" * 40)):
            with self.subTest(main=main, tag=tag), patch.object(publish_release, "git", return_value="base"), \
                    patch.object(publish_release, "remote_refs", return_value=(main, tag)), \
                    self.assertRaises(ValueError):
                publish_release.check_remote_tag("a" * 40)

    @contextmanager
    def release_job(self):
        with patch.object(publish_release, "git", return_value="a" * 40), \
                patch.object(publish_release, "gh") as gh, \
                patch.object(publish_release, "check_remote_tag", return_value="base") as tag, \
                patch.object(publish_release, "check_bundle", return_value=self.hashes) as bundle, \
                patch.object(publish_release, "publish_draft") as promote, \
                patch.object(publish_release, "check_online", return_value=self.hashes) as online, \
                patch.object(publish_release, "advance_main") as advance:
            yield gh, tag, bundle, promote, online, advance

    def test_tag_job_verifies_draft_and_downloads_before_advancing(self):
        with self.release_job() as (gh, tag, bundle, promote, online, advance):
            events = []
            bundle.side_effect = lambda *_: events.append("verify") or self.hashes
            promote.side_effect = lambda *_: events.append("publish")
            online.side_effect = lambda *_: events.append("download") or self.hashes
            advance.side_effect = lambda *_: events.append("advance")
            publish_release.finish("A" * 40, self.tag_event())
            self.assertEqual(events, ["verify", "publish", "download", "advance"])
            self.assertEqual(gh.call_args.args[:3], ("release", "download", publish_release.TAG))
            self.assertEqual(bundle.call_args.args[1:], ("A" * 40, "a" * 40))
            promote.assert_called_once_with(self.hashes)
            advance.assert_called_once_with("a" * 40)

    def test_invalid_signature_or_changed_tag_never_promotes_draft(self):
        for error in ("signature", "ref"):
            with self.subTest(error=error), self.release_job() as (_, tag, bundle, promote, _, advance):
                if error == "signature":
                    bundle.side_effect = ValueError("signature")
                else:
                    tag.side_effect = ["base", ValueError("ref")]
                with self.assertRaisesRegex(ValueError, error):
                    publish_release.finish("A" * 40, self.tag_event())
                promote.assert_not_called()
                advance.assert_not_called()

    def test_different_public_downloads_never_advance_main(self):
        with self.release_job() as (_, _, _, _, online, advance):
            online.return_value = {}
            with self.assertRaises(ValueError):
                publish_release.finish("A" * 40, self.tag_event())
            advance.assert_not_called()

    def test_a_verified_rerun_does_not_push_main_again(self):
        with self.release_job() as (_, tag, _, _, _, advance):
            tag.return_value = "a" * 40
            publish_release.finish("A" * 40, self.tag_event())
            advance.assert_not_called()

    def test_main_update_never_uses_force(self):
        with patch.object(publish_release.subprocess, "run") as run:
            publish_release.advance_main("a" * 40)
        args = run.call_args.args[0]
        self.assertIn("force=false", args)
        self.assertIn("sha=" + "a" * 40, args)
        self.assertTrue(run.call_args.kwargs["check"])


@patch.object(package, "LINUX_RELEASE", False)
class BinaryPublicationTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        base = publish_release.URL + "/releases"
        header = (f"[Download]({base}/download/{publish_release.TAG}/{package.TAG}-windows-x64.zip) "
                  f"[Release]({base}/tag/{publish_release.TAG})")
        self.files = {"VERSION": (package.VERSION + "\n").encode(),
                      "README.md": header.encode(), "README.zh-CN.md": header.encode(),
                      "src/main.cpp": b"int main() { return 0; }\n"}
        self.names = ["CorgiDesk.exe"] + [f"{package.TAG}-{kind}.zip"
                                         for kind in ("windows-x64", "source", "repository")]
        (self.root / self.names[0]).write_bytes(b"release executable")
        self.portable()
        (self.root / self.names[2]).write_bytes(b"private offline sources")
        (self.root / self.names[3]).write_bytes(package.repository_bytes(self.files.items()))
        self.manifest()
        for name in (verify_release.SIGNATURE, verify_release.PUBLIC_KEY):
            (self.root / name).write_bytes(b"fixture")

    def portable(self, image=b"release executable"):
        with ZipFile(self.root / self.names[1], "w") as archive:
            archive.writestr("CorgiDesk.exe", image)
            archive.writestr("VERSION", package.VERSION + "\n")

    def manifest(self):
        (self.root / verify_release.MANIFEST).write_text(
            "".join(f"{package.digest(self.root / name)}  {name}\n" for name in self.names), encoding="ascii")

    @contextmanager
    def checked(self, files=None):
        source = io.BytesIO()
        with ZipFile(source, "w") as archive:
            for name, data in (self.files if files is None else files).items():
                archive.writestr(name, data)

        def verify(folder, fingerprint, only=None, *, public_only=False):
            return verify_release.check_files(folder, (folder / verify_release.MANIFEST).read_bytes(), only,
                                              public_only=public_only)

        with patch.object(verify_release, "verify", side_effect=verify), \
                patch.object(package, "source_files", return_value=list(self.files)), \
                patch.object(publish_release.subprocess, "check_output", return_value=source.getvalue()):
            yield

    def test_public_downloads_omit_private_source_archives(self):
        with self.checked():
            hashes = publish_release.signed_hashes(self.root, "A" * 40)
        self.assertEqual(set(hashes), {self.names[0], self.names[1], verify_release.MANIFEST,
                                      verify_release.SIGNATURE, verify_release.PUBLIC_KEY})

    def test_legacy_release_keeps_all_seven_published_files(self):
        with self.checked(), patch.object(package, "BINARY_RELEASE", False):
            self.assertEqual(len(publish_release.signed_hashes(self.root, "A" * 40)), 7)

    def test_public_bundle_verifies_git_sources_without_downloading_source_archives(self):
        for name in self.names[2:]:
            (self.root / name).unlink()
        with self.checked():
            self.assertEqual(len(publish_release.check_bundle(self.root, "A" * 40, "a" * 40)), 5)

    def test_changed_commit_is_rejected_even_with_unchanged_signed_binaries(self):
        changed = dict(self.files, **{"src/main.cpp": b"different source"})
        with self.checked(changed), self.assertRaisesRegex(ValueError, "SHA-256"):
            publish_release.check_bundle(self.root, "A" * 40, "a" * 40)

    def test_unreviewed_extra_file_is_rejected(self):
        changed = dict(self.files, **{"private.txt": b"not allowlisted"})
        with self.checked(changed), self.assertRaisesRegex(ValueError, "file list"):
            publish_release.check_bundle(self.root, "A" * 40, "a" * 40)

    def test_portable_executable_must_match_the_standalone(self):
        self.portable(b"different executable")
        self.manifest()
        with self.checked(), self.assertRaisesRegex(ValueError, "portable"):
            publish_release.check_bundle(self.root, "A" * 40, "a" * 40)

    def test_repository_snapshot_is_independent_of_order_and_machine(self):
        one = package.repository_bytes(self.files.items())
        self.assertEqual(one, package.repository_bytes(reversed(list(self.files.items()))))
        with ZipFile(io.BytesIO(one)) as archive:
            self.assertTrue(all(item.date_time == (1980, 1, 1, 0, 0, 0) and item.compress_type == 0
                                and item.create_system == 0 for item in archive.infolist()))

    def test_extra_source_attachment_prevents_publication(self):
        with self.checked():
            hashes = publish_release.signed_hashes(self.root, "A" * 40)
        assets = [dict(name=name, state="uploaded", digest=value) for name, value in hashes.items()]
        assets.append(dict(name=self.names[2], state="uploaded", digest="sha256:" + "0" * 64))
        release = dict(tagName=publish_release.TAG, isPrerelease=True, assets=assets)
        with self.assertRaisesRegex(ValueError, "assets"):
            publish_release.check_release(release, hashes)


class PreviewAuditTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.preview = Path(folder.name)
        (self.preview / "package-lock.json").write_text(
            '{"packages":{"":{},"node_modules/demo":{"version":"1.0.0","dev":true}}}', encoding="utf-8")
        output = patch("check_dependencies.print")
        self.addCleanup(output.stop)
        output.start()

    @staticmethod
    def result(total=1, issues=0):
        report = {"metadata": {"dependencies": {"total": total}, "vulnerabilities": {"total": issues}},
                  "vulnerabilities": {"demo": {}} if issues else {}}
        return subprocess.CompletedProcess([], 0, json.dumps(report).encode())

    @patch("check_dependencies.subprocess.run")
    def test_retry_without_installing_or_omitting_dev_dependencies(self, run):
        run.side_effect = [subprocess.CompletedProcess([], 1, b'{"message":"ETIMEDOUT"}'), self.result()]
        self.assertEqual(check_dependencies.audit_preview(self.preview), 0)
        for invocation in run.call_args_list:
            self.assertEqual(invocation.kwargs["cwd"], self.preview)
            args = invocation.args[0]
            self.assertEqual(args[1], "audit")
            self.assertNotIn("fix", args)
            self.assertTrue({"--package-lock-only", "--include=dev", "--ignore-scripts",
                             "--no-offline", "--audit"} <= set(args))

    @patch("check_dependencies.subprocess.run")
    def test_unavailable_registry_is_not_a_clean_report(self, run):
        run.return_value = subprocess.CompletedProcess([], 1, b'{"error":{"code":"ETIMEDOUT"}}')
        with self.assertRaisesRegex(RuntimeError, "unavailable"):
            check_dependencies.audit_preview(self.preview)
        self.assertEqual(run.call_count, 2)

    @patch("check_dependencies.subprocess.run")
    def test_incomplete_json_is_retried(self, run):
        run.side_effect = [subprocess.CompletedProcess([], 1, b'{"metadata":'), self.result()]
        self.assertEqual(check_dependencies.audit_preview(self.preview), 0)
        self.assertEqual(run.call_count, 2)

    @patch("check_dependencies.subprocess.run")
    def test_missing_lockfile_entries_fail_the_check(self, run):
        run.return_value = self.result(total=0)
        with self.assertRaisesRegex(ValueError, "coverage"):
            check_dependencies.audit_preview(self.preview)

    @patch("check_dependencies.subprocess.run")
    def test_advisories_fail_even_when_npm_returns_zero(self, run):
        run.return_value = self.result(issues=1)
        self.assertNotEqual(check_dependencies.audit_preview(self.preview), 0)
        run.assert_called_once()

    @patch("check_dependencies.subprocess.run")
    def test_npm_failure_is_preserved_even_with_zero_advisories(self, run):
        run.return_value = self.result()
        run.return_value.returncode = 1
        self.assertNotEqual(check_dependencies.audit_preview(self.preview), 0)


class ReleaseTests(unittest.TestCase):
    def test_portable_archive_includes_licenses_linked_in_third_party_notices(self):
        notices = (ROOT / "THIRD_PARTY.md").read_text(encoding="utf-8")
        for name in re.findall(r"\]\((licenses/[^)]+)\)", notices):
            self.assertIn(name, package.COMMON)

    def test_public_guides_start_with_the_first_public_preview(self):
        for name in package.COMMON + ["CONTRIBUTING.md"]:
            if not name.endswith(".md"):
                continue
            with self.subTest(name=name):
                text = (ROOT / name).read_text(encoding="utf-8")
                self.assertNotRegex(text, r"(?i)旧版|旧记录|on upgrade|older versions|local candidate")
                self.assertNotRegex(text, r"(?i)(?:0\.10\.0-|\s)beta\.[1-5]\b")
        changelog = (ROOT / "CHANGELOG.md").read_text(encoding="utf-8")
        self.assertIn("首次公开预览", changelog)
        self.assertIn("First public preview", changelog)
        notices = (ROOT / "THIRD_PARTY.md").read_text(encoding="utf-8")
        self.assertIn("Copyright 2026 CorgiDesk contributors", notices)

    def test_trial_materials_ship_with_the_homepages_and_the_issue_template(self):
        template = ".github/ISSUE_TEMPLATE/first_connection.md"
        self.assertIn(template, package.SOURCE_ONLY)
        self.assertIn("COMPATIBILITY.md", package.COMMON)
        self.assertIn("docs/first-session.gif", package.COMMON)
        self.assertTrue((ROOT / "docs/first-session.gif").read_bytes().startswith(b"GIF89a"))
        for name, nearby in (("README.md", "Find nearby Macs"), ("README.zh-CN.md", "查找附近的 Mac")):
            with self.subTest(name=name):
                text = (ROOT / name).read_text(encoding="utf-8")
                self.assertIn("docs/first-session.gif", text.partition("\n## ")[0])
                matrix = "COMPATIBILITY.md#english" if name == "README.md" else "COMPATIBILITY.md"
                self.assertIn(f"({matrix})", text)
                self.assertIn("?template=first_connection.md", text)
                self.assertIn(nearby, text)
        signing = (ROOT / "SIGNING.md").read_text(encoding="utf-8")
        for illustration in ("docs/smartscreen.png", "docs/smartscreen.en.png"):
            self.assertIn(illustration, package.COMMON)
            self.assertIn(illustration, signing)

    def test_first_connection_reports_go_to_the_existing_trial(self):
        trial = "https://github.com/chenhm26/CorgiDesk/discussions/2"
        for name in ("README.md", "README.zh-CN.md", "COMPATIBILITY.md"):
            with self.subTest(page=name):
                text = (ROOT / name).read_text(encoding="utf-8")
                if name.startswith("README"):
                    text = text.partition("docs/first-session.gif")[0]
                self.assertIn(f"({trial})", text)

    def test_public_measurements_are_traceable_in_both_languages(self):
        matrix = (ROOT / "COMPATIBILITY.md").read_text(encoding="utf-8")
        chinese, sep, english = matrix.partition("\n## English\n")
        self.assertTrue(sep)
        for section in (chinese, english):
            with self.subTest(heading=section.splitlines()[1]):
                self.assertIn("0.14.0-beta.33", section)
                self.assertIn("331bcbb4", section)
                self.assertIn("27.3.1", section)
                self.assertIn("P95", section)
                self.assertIn("897", section)
                self.assertIn("3590.8 ms", section)

    def test_tailnet_results_distinguish_media_from_route(self):
        for name in ("TAILSCALE.md", "TAILSCALE.en.md"):
            with self.subTest(guide=name):
                text = (ROOT / name).read_text(encoding="utf-8")
                for term in ("beta.33", "DERP", "H.264", "AAC", "29.9 fps", "MEDIA_NO_UDP"):
                    self.assertIn(term, text)

    def test_english_homepage_and_chinese_translation_link_to_matching_guides(self):
        for name, other, suffix in (("README.md", "README.zh-CN.md", ".en"),
                                    ("README.zh-CN.md", "README.md", "")):
            with self.subTest(name=name):
                self.assertIn(name, package.COMMON)
                readme = (ROOT / name).read_text(encoding="utf-8")
                self.assertIn(f"({other})", readme.partition("\n## ")[0])
                for theme, attribute in (("", "src"), (".dark", "srcset")):
                    image = f"docs/connect{theme}{suffix}.png"
                    self.assertIn(image, package.COMMON)
                    self.assertIn(f'{attribute}="{image}"', readme)
                self.assertIn(f"(PRIVACY{suffix}.md)", readme)
                for guide in (f"MAC_SETUP{suffix}.md", f"USER_GUIDE{suffix}.md"):
                    self.assertIn(guide, package.COMMON)
                    self.assertIn(f"({guide})", readme)
                    self.assertIn(f"({name})", (ROOT / guide).read_text(encoding="utf-8"))

    def test_homepage_shows_test_scope_and_links_to_offline_reference_cards(self):
        for home, suffix in (("README.md", ".en"), ("README.zh-CN.md", "")):
            intro = (ROOT / home).read_text(encoding="utf-8").partition("docs/first-session.gif")[0]
            with self.subTest(home=home):
                self.assertIn("Mac mini", intro)
                self.assertIn("Windows 10", intro)
                self.assertIn("Windows 11", intro)
                self.assertIn("Intel", intro)
            for topic, examples in (("SHORTCUTS", ("F6", "F7", "F10", "Ctrl+Tab", "Command")),
                                    ("AWAY", ("FileVault", "VPN", "Mac mini"))):
                name = f"{topic}{suffix}.md"
                with self.subTest(name=name):
                    self.assertIn(f"({name})", intro)
                    self.assertIn(name, package.COMMON)
                    text = (ROOT / name).read_text(encoding="utf-8")
                    self.assertIn(f"({home})", text)
                    for example in examples:
                        self.assertIn(example, text)

    def test_remote_guide_separates_network_relay_and_viewer_fallback(self):
        for suffix, home, actions in (
                ("", "README.zh-CN.md", ("切换为标准模式", "改用兼容 TCP", "切换为共享原屏")),
                (".en", "README.md", ("Use standard mode", "Use Compatible TCP", "Share Mac screen"))):
            page = f"TAILSCALE{suffix}.md"
            with self.subTest(page=page):
                self.assertIn(page, package.COMMON)
                for entry in (home, f"MAC_SETUP{suffix}.md", f"AWAY{suffix}.md"):
                    self.assertIn(f"({page})", (ROOT / entry).read_text(encoding="utf-8"))
                text = (ROOT / page).read_text(encoding="utf-8")
                for term in ("tailscale ping", "DERP", "5900", "MEDIA_NO_UDP", "beta.9", *actions):
                    self.assertIn(term, text)

    def test_homepage_measurements_link_to_the_matching_test_conditions(self):
        matrix = (ROOT / "COMPATIBILITY.md").read_text(encoding="utf-8")
        for name, heading, scope in (("README.zh-CN.md", "虚拟屏实测", "本地预览"),
                                     ("README.md", "Virtual display measurements", "local preview")):
            with self.subTest(home=name):
                intro = (ROOT / name).read_text(encoding="utf-8").partition("docs/first-session.gif")[0]
                anchor = heading.lower().replace(" ", "-")
                self.assertIn(f"(COMPATIBILITY.md#{anchor})", intro)
                section = matrix.partition(f"### {heading}\n")[2].partition("\n##")[0]
                self.assertIn(scope, intro)
                self.assertIn(scope, section)
                self.assertIn("Retina", intro)
                self.assertIn("Retina", section)
                for unit in ("fps", "ms"):
                    readings = re.findall(rf"\d+(?:\.\d+)? {unit}\b", intro)
                    self.assertTrue(readings, f"Missing {unit} on {name}")
                    for reading in readings:
                        self.assertIn(reading, section)

    def test_linux_preview_guide_matches_current_build_and_both_homepages(self):
        guide = (ROOT / "docs/Linux.md").read_text(encoding="utf-8")
        for extension in ("deb", "AppImage"):
            self.assertIn(f"{package.TAG}-linux-x86_64.{extension}", guide)
        for name in package.READMES:
            self.assertIn("(docs/Linux.md", (ROOT / name).read_text(encoding="utf-8"))
        for name in ("docs/Linux.md", "docs/linux-connect.png", "docs/linux-dark.png"):
            self.assertIn(name, package.COMMON)

    def test_illustrated_mac_setup_is_available_offline_in_both_languages(self):
        for language, suffix in (("zh", ""), ("en", ".en")):
            guide = f"MAC_SETUP{suffix}.md"
            text = (ROOT / guide).read_text(encoding="utf-8")
            for step in range(1, 5):
                art = f"docs/setup-{language}-{step}.png"
                self.assertIn(art, package.COMMON)
                self.assertIn(art, text)
                self.assertTrue((ROOT / art).read_bytes().startswith(b"\x89PNG\r\n\x1a\n"))

    def test_guides_and_privacy_summary_explain_optional_password_storage(self):
        for suffix, label, default, storage, remove, stale in (
                ("", "在本机记住密码", "默认关闭", "Windows 凭据管理器", "移除密码",
                 ("程序不保存密码", "CorgiDesk 不保存登录密码", "CorgiDesk 不保存密码")),
                (".en", "Remember password", "off by default", "Windows Credential Manager", "Remove password",
                 ("CorgiDesk never saves",))):
            for doc in ("MAC_SETUP", "USER_GUIDE", "PRIVACY"):
                name = f"{doc}{suffix}.md"
                text = (ROOT / name).read_text(encoding="utf-8")
                summary = text.split("\n\n")[1] if doc == "PRIVACY" else text
                terms = (storage,) if doc == "PRIVACY" else (f"(PRIVACY{suffix}.md)",)
                if doc == "MAC_SETUP":
                    terms += (storage, remove)
                with self.subTest(name=name):
                    for term in (label, default, *terms):
                        self.assertTrue(term in summary, f"{name} is missing {term!r}")
                    for claim in stale:
                        self.assertFalse(claim in text, f"{name} still says {claim!r}")

    def test_first_connection_guides_cover_text_and_file_permissions(self):
        for suffix, home, labels in (
                ("", "README.zh-CN.md", ("仅查看屏幕", "开启文字互传", "共享设置")),
                (".en", "README.md", ("View only", "Share text", "Sharing settings"))):
            for name in (home, f"MAC_SETUP{suffix}.md", f"USER_GUIDE{suffix}.md"):
                text = (ROOT / name).read_text(encoding="utf-8")
                for label in labels:
                    with self.subTest(name=name, label=label):
                        self.assertTrue(label in text, f"{name} is missing the control {label!r}")

    def test_repeated_copy_explains_how_to_retrieve_the_same_finder_selection(self):
        for guide, route in (("USER_GUIDE.md", "传输 → 接收到 Windows → 从访达复制到剪贴板"),
                             ("USER_GUIDE.en.md", "Transfer → Receive on Windows → Copy from Finder to clipboard")):
            with self.subTest(guide=guide):
                paragraphs = (ROOT / guide).read_text(encoding="utf-8").split("\n\n")
                self.assertTrue(any("F6" in text and route in text for text in paragraphs),
                                f"Missing separate text and file recovery instructions in {guide}")

    def test_device_help_and_data_location_are_available_offline(self):
        for suffix in ("", ".en"):
            with self.subTest(suffix=suffix):
                image = f"docs/devices{suffix}.png"
                self.assertIn(image, package.COMMON)
                self.assertTrue((ROOT / image).read_bytes().startswith(b"\x89PNG\r\n\x1a\n"))
                guide = (ROOT / f"USER_GUIDE{suffix}.md").read_text(encoding="utf-8")
                self.assertIn(f"({image})", guide)
                privacy = (ROOT / f"PRIVACY{suffix}.md").read_text(encoding="utf-8")
                self.assertIn("devices.dat", privacy)
                self.assertIn("devices.dat.ime", privacy)
                self.assertIn("devices.dat.logins", privacy)
                self.assertIn("Windows Credential Manager" if suffix else "Windows 凭据管理器", privacy)

    def test_embedded_notices_explain_device_checks_and_temporary_wake_addresses(self):
        for suffix, topics in (
            ("", ("端口", "不定时轮询", "邻居记录", "切网", "重新授权", "确认唤醒")),
            (".en", ("port", "timer", "neighbor records", "network change", "new grant", "Confirm wake")),
        ):
            with self.subTest(language=suffix):
                notice = (ROOT / f"PRIVACY{suffix}.md").read_text(encoding="utf-8")
                for topic in topics:
                    self.assertIn(topic, notice)

    def test_copy_checks_are_explained_in_both_languages(self):
        for suffix, terms in (("", ("复制前后", "Mac 剪贴板")), (".en", ("before and after", "Mac clipboard"))):
            illustration = f"docs/clipboard{suffix}.png"
            self.assertIn(illustration, package.COMMON)
            self.assertIn(illustration, (ROOT / f"USER_GUIDE{suffix}.md").read_text(encoding="utf-8"))
            for name in ("PRIVACY", "USER_GUIDE"):
                with self.subTest(language=suffix, document=name):
                    text = (ROOT / f"{name}{suffix}.md").read_text(encoding="utf-8")
                    for term in terms:
                        self.assertIn(term, text)

    def test_both_guides_cover_the_session_sidebar_and_the_keyboard_path(self):
        for suffix, topics in (("", ("聚焦工具栏", "会话设置", "开启文字互传", "文字互传已开", "打开所在文件夹")),
                               (".en", ("Focus Toolbar", "Session settings", "Share text", "Text on", "Open folder"))):
            with self.subTest(language=suffix):
                guide = (ROOT / f"USER_GUIDE{suffix}.md").read_text(encoding="utf-8")
                for topic in topics:
                    self.assertIn(topic, guide)

    def test_readme_downloads_are_visible_and_match_the_published_release(self):
        project = "https://github.com/chenhm26/CorgiDesk"
        # VERSION can advance before a public build is available.
        signing = (ROOT / "SIGNING.md").read_text(encoding="utf-8")
        release = re.search(rf"{re.escape(project)}/releases/tag/(v[\w.-]+)\)", signing)
        self.assertIsNotNone(release)
        tag = release.group(1)
        for name in ("README.md", "README.zh-CN.md"):
            with self.subTest(name=name):
                readme = (ROOT / name).read_text(encoding="utf-8")
                header = readme.partition("<details")[0].partition("\n## ")[0]
                self.assertIn(f"]({project}/releases/download/{tag}/CorgiDesk-{tag}-windows-x64.zip)", header)
                self.assertNotIn("-source.zip", readme)
                self.assertNotIn("-repository.zip", readme)
                self.assertIn(f"]({project}/releases/tag/{tag})", header)
                self.assertIn(f"{project}/issues", readme)

    def test_homepages_explain_free_downloads_and_third_party_services(self):
        for name, terms in (
                ("README.zh-CN.md", ("免费开源", "无需购买或激活", "第三方收费服务与项目作者无关")),
                ("README.md", ("free and open source", "No purchase or activation",
                               "Paid third-party services are independent of the project"))):
            with self.subTest(name=name):
                intro = (ROOT / name).read_text(encoding="utf-8").partition("\n## ")[0]
                self.assertIn("](https://github.com/chenhm26/CorgiDesk/releases)", intro)
                for term in terms:
                    self.assertIn(term, intro)

    def test_security_reports_use_private_advisories(self):
        project = "https://github.com/chenhm26/CorgiDesk"
        security = (ROOT / "SECURITY.md").read_text(encoding="utf-8")
        self.assertEqual(security.count(project + "/security/advisories/new"), 2)

    def test_package_entry_points(self):
        for command in (["tools/package.py"], ["-m", "tools.package"]):
            with self.subTest(command=command):
                result = subprocess.run([sys.executable, *command, "--help"], cwd=ROOT, capture_output=True)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn(b"--gpg-fingerprint", result.stdout)

    def test_update_review_uses_numeric_versions_and_ignores_unstable_files(self):
        index = ('<a href="sample-8.1.9.tar.xz">x</a><a href="sample-8.1.10.tar.xz">x</a>'
                 '<a href="sample-9.0-rc1.tar.xz">x</a><a href="sample-10.0.tar.xz.asc">x</a>')
        self.assertEqual(check_dependencies.latest(index, "sample-", ".tar.xz"), "8.1.10")

    def test_update_review_checks_all_pinned_libraries(self):
        self.assertEqual(set(check_dependencies.pins()), {"webview2-loader", "nettle", "gmp", "zlib"})
        with self.assertRaises(ValueError):
            check_dependencies.latest("empty", "sample-", "-x86_64.pkg.tar.zst")

    def test_missing_embedded_licenses_prevent_distribution(self):
        with tempfile.TemporaryDirectory() as folder:
            target = Path(folder) / "CorgiDesk.exe"
            target.write_bytes(b"no license data")
            with self.assertRaisesRegex(ValueError, "LICENSE"):
                package.check_licenses(target, Path(folder))

    def test_existing_output_is_not_replaced(self):
        with tempfile.TemporaryDirectory() as folder:
            build = Path(folder)
            output = build / package.TAG
            output.mkdir()
            old = output / "CorgiDesk.exe"
            old.write_bytes(b"previous")
            with self.assertRaises(FileExistsError):
                package.bundle(build, build)
            self.assertEqual(old.read_bytes(), b"previous")

    def test_public_files_are_safe_and_include_maintenance_materials(self):
        files = set(package.source_files())
        self.assertTrue({"SECURITY.md", "CHANGELOG.md", "BRANDING.md", "VERSION",
                         ".github/ISSUE_TEMPLATE/bug_report.md", ".github/pull_request_template.md",
                         ".github/dependabot.yml", "tools/sign.ps1", "tools/check_dependencies.py"} <= files)
        self.assertFalse(any(p.startswith((".git/", "build", "vendor-cache/", "dist/")) for p in files))
        self.assertTrue({"tools/verify_release.py", "tools/publish_release.py", "tests/gpg_release.py"} <= files)
        self.assertIn("SIGNING.md", package.COMMON)
        for readme in ("README.md", "README.zh-CN.md"):
            self.assertIn("(SIGNING.md)", (ROOT / readme).read_text(encoding="utf-8"))
        self.assertNotIn("IMPLEMENTATION_PLAN.md", files)
        self.assertNotIn("cmake/build-media.sh", files)
        self.assertNotIn("cmake/AppleMedia.cmake", files)
        self.assertIn("src/media_audio.cpp", files)
        self.assertTrue({"cmake/ProtocolTests.cmake", "cmake/Linux.cmake",
                         "src/linux/transport.cpp", "src/linux/transport.hpp", "tools/package_linux.py",
                         "assets/corgidesk.desktop", "docs/Linux.md", ".github/workflows/linux.yml"} <= files)

    def test_fictional_mac_file_url_is_not_a_windows_drive(self):
        package.check_text("tests/example.py", "file:///Users/demo/Document")

    def test_rejects_sensitive_text_without_echoing_it(self):
        for value in ["-----BEGIN " + "PRIVATE KEY-----", "github_" + "pat_" + "a" * 65,
                      "C:" + "/Users/" + "privateuser", "x" + "@example.invalid"]:
            with self.subTest(value=value[:3]), self.assertRaises(ValueError) as error:
                package.check_text("src/example.cpp", value)
            self.assertNotIn(value, str(error.exception))

    def test_rejects_armored_private_key_in_release_text(self):
        with self.assertRaises(ValueError):
            package.check_text("README.md", "-----BEGIN PGP " + "PRIVATE KEY BLOCK-----")

    def test_requested_gpg_signing_requires_a_full_fingerprint(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            for invalid in ("", "A" * 16):
                with self.assertRaisesRegex(ValueError, "fingerprint"):
                    package.bundle(root, root, gpg_fingerprint=invalid)
            self.assertFalse((root / package.TAG).exists())

    def test_only_dedicated_public_identity_can_be_exported(self):
        pin = "A" * 40
        identity = b"uid:::::::::CorgiDesk Release:\n"
        primary = b"pub:::::::::\nfpr:::::::::" + pin.encode() + b":\n"
        extra = b"uid:::::::::Personal <user" + b"@example.invalid>:\n"
        package.check_release_identity(primary + identity, pin)
        for data in (primary, primary + extra, primary + identity + extra,
                     primary + identity + b"uat:::::::::photo:\n", (primary + identity) * 2,
                     primary.replace(b"A", b"B") + identity):
            with self.subTest(size=len(data)), self.assertRaises(ValueError) as error:
                package.check_release_identity(data, pin)
            self.assertNotIn("Personal", str(error.exception))
            self.assertNotIn("@", str(error.exception))

    @contextmanager
    def release_build(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(package, "LINUX_RELEASE", False):
            root = Path(folder)
            (root / "CorgiDesk.exe").write_bytes(b"original")
            for component in ("webview2-loader", "zlib"):
                license_dir = root / "_deps/ucrt64/share/licenses" / component
                license_dir.mkdir(parents=True)
                (license_dir / "LICENSE").write_bytes(b"fixture")
            with patch.multiple(package, check_version=DEFAULT, check_licenses=DEFAULT,
                                check_documents=DEFAULT, dependencies=DEFAULT,
                                stage_public_key=DEFAULT, verify_rebuild=DEFAULT, sign=DEFAULT,
                                sign_manifest=DEFAULT) as calls:
                yield root, calls
            self.assertEqual((root / "CorgiDesk.exe").read_bytes(), b"original")

    def test_stale_embedded_documents_block_unsigned_bundle(self):
        with self.release_build() as (root, calls):
            calls["check_documents"].side_effect = ValueError("Outdated CHANGELOG.md")
            with self.assertRaisesRegex(ValueError, "CHANGELOG"):
                package.bundle(root, root)
            calls["verify_rebuild"].assert_not_called()
            self.assertFalse((root / package.TAG).exists())

    def test_rebuild_failure_blocks_both_signers(self):
        windows = {"thumbprint": "A" * 40, "timestamp": "https://example.invalid"}
        gpg = {"gpg_fingerprint": "B" * 40}
        for options in (windows, gpg, {**windows, **gpg}):
            with self.subTest(options=options), self.release_build() as (root, calls):
                calls["verify_rebuild"].side_effect = ValueError("different program")
                with self.assertRaisesRegex(ValueError, "different program"):
                    package.bundle(root, root, **options)
                calls["sign"].assert_not_called()
                calls["sign_manifest"].assert_not_called()
                self.assertFalse((root / package.TAG).exists())

    def test_both_signatures_cover_the_correct_bytes(self):
        with self.release_build() as (root, calls):
            def simulate_windows(exe, thumbprint, timestamp):
                calls["verify_rebuild"].assert_called_once()
                self.assertEqual(exe.read_bytes(), b"original")
                exe.write_bytes(b"windows signed fixture")

            def simulate_gpg(output, fingerprint):
                calls["sign"].assert_called_once()
                sums = (output / verify_release.MANIFEST).read_bytes()
                self.assertEqual(len(verify_release.check_files(output, sums)), 4)
                with ZipFile(output / f"{package.TAG}-windows-x64.zip") as portable:
                    self.assertEqual(portable.read("CorgiDesk.exe"), b"windows signed fixture")

            calls["sign"].side_effect = simulate_windows
            calls["sign_manifest"].side_effect = simulate_gpg
            package.bundle(root, root, "A" * 40, "https://example.invalid", "B" * 40)
            calls["sign_manifest"].assert_called_once()

    def test_development_package_needs_no_rebuild_or_signature(self):
        with self.release_build() as (root, calls):
            package.bundle(root, root)
            calls["verify_rebuild"].assert_not_called()
            calls["sign"].assert_not_called()
            calls["sign_manifest"].assert_not_called()
            self.assertEqual(len(list((root / package.TAG).iterdir())), 5)

    def test_gpg_failure_discards_staged_files(self):
        with self.release_build() as (root, calls):
            calls["sign_manifest"].side_effect = FileNotFoundError("GnuPG")
            with self.assertRaisesRegex(FileNotFoundError, "GnuPG"):
                package.bundle(root, root, gpg_fingerprint="F" * 40)
            calls["sign_manifest"].assert_called_once()
            self.assertEqual(sorted(p.name for p in root.iterdir()), ["CorgiDesk.exe", "_deps"])

    def test_unsigned_file_cannot_pass_a_signing_request(self):
        with tempfile.TemporaryDirectory() as folder:
            target = Path(folder) / "CorgiDesk.exe"
            target.write_bytes(b"unsigned")
            with self.assertRaises(subprocess.CalledProcessError) as failure:
                package.sign(target, "0" * 40, "https://example.invalid/timestamp")
            self.assertEqual(failure.exception.returncode, 2)
            self.assertEqual(target.read_bytes(), b"unsigned")

    def test_missing_signing_settings_do_not_fall_back_to_unsigned(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            for thumbprint, timestamp in (("", ""), ("0" * 40, None), (None, "https://example.invalid")):
                with self.subTest(thumbprint=thumbprint), self.assertRaisesRegex(ValueError, "sign-with"):
                    package.bundle(root, root, thumbprint, timestamp)
            self.assertFalse((root / package.TAG).exists())


if __name__ == "__main__":
    unittest.main()
