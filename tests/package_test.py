"""Release checks run on synthetic files. Never write to the user's dist folder."""
from contextlib import contextmanager
import hashlib
from pathlib import Path
import re
import subprocess
import sys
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

    def test_pin_requires_a_full_fingerprint(self):
        self.assertEqual(verify_release.fingerprint("ab " * 20), "AB" * 20)
        for value in ("", "A" * 16, "F" * 39, "z" * 40, "--help"):
            with self.assertRaises(ValueError):
                verify_release.fingerprint(value)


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

    def test_online_check_downloads_exact_version_and_verifies_the_signed_files(self):
        with patch.object(publish_release, "view", return_value=self.release(False)), \
                patch.object(publish_release, "gh") as gh, \
                patch.object(publish_release, "check_links") as links, \
                patch.object(publish_release, "signed_hashes", return_value=self.hashes) as verify:
            publish_release.check_online("A" * 40)
            self.assertEqual([c.args[0] for c in links.call_args_list], ["README.md", "README.en.md"])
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


class ReleaseTests(unittest.TestCase):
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

    def test_illustrated_mac_setup_is_available_offline_in_both_languages(self):
        for language, suffix in (("zh", ""), ("en", ".en")):
            guide = f"MAC_SETUP{suffix}.md"
            self.assertIn(guide, package.COMMON)
            self.assertIn(f"({guide})", (ROOT / f"README{suffix}.md").read_text(encoding="utf-8"))
            text = (ROOT / guide).read_text(encoding="utf-8")
            for step in range(1, 5):
                art = f"docs/setup-{language}-{step}.png"
                self.assertIn(art, package.COMMON)
                self.assertIn(art, text)
                self.assertTrue((ROOT / art).read_bytes().startswith(b"\x89PNG\r\n\x1a\n"))

    def test_device_help_and_data_location_are_available_offline(self):
        for suffix in ("", ".en"):
            with self.subTest(suffix=suffix):
                image = f"docs/devices{suffix}.png"
                self.assertIn(image, package.COMMON)
                self.assertTrue((ROOT / image).read_bytes().startswith(b"\x89PNG\r\n\x1a\n"))
                readme = (ROOT / f"README{suffix}.md").read_text(encoding="utf-8")
                self.assertIn(f"({image})", readme)
                privacy = (ROOT / f"PRIVACY{suffix}.md").read_text(encoding="utf-8")
                self.assertIn("devices.dat", privacy)

    def test_readme_downloads_are_visible_and_match_the_published_release(self):
        project = "https://github.com/chenhm26/CorgiDesk"
        # VERSION can advance before a public build is available.
        signing = (ROOT / "SIGNING.md").read_text(encoding="utf-8")
        release = re.search(rf"{re.escape(project)}/releases/tag/(v[\w.-]+)\)", signing)
        self.assertIsNotNone(release)
        tag = release.group(1)
        for name in ("README.md", "README.en.md"):
            with self.subTest(name=name):
                readme = (ROOT / name).read_text(encoding="utf-8")
                header = readme.partition("<details")[0].partition("\n## ")[0]
                for kind in ("windows-x64", "source"):
                    self.assertIn(f"]({project}/releases/download/{tag}/CorgiDesk-{tag}-{kind}.zip)", header)
                self.assertIn(f"]({project}/releases/tag/{tag})", header)
                self.assertIn(f"{project}/issues", readme)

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
        for readme in ("README.md", "README.en.md"):
            self.assertIn("(SIGNING.md)", (ROOT / readme).read_text(encoding="utf-8"))
        self.assertNotIn("IMPLEMENTATION_PLAN.md", files)
        self.assertNotIn("cmake/build-media.sh", files)
        self.assertNotIn("cmake/AppleMedia.cmake", files)
        self.assertIn("src/media_audio.cpp", files)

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
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "CorgiDesk.exe").write_bytes(b"original")
            for component in ("webview2-loader", "zlib"):
                license_dir = root / "_deps/ucrt64/share/licenses" / component
                license_dir.mkdir(parents=True)
                (license_dir / "LICENSE").write_bytes(b"fixture")
            with patch.multiple(package, check_version=DEFAULT, check_licenses=DEFAULT, dependencies=DEFAULT,
                                stage_public_key=DEFAULT, verify_rebuild=DEFAULT, sign=DEFAULT,
                                sign_manifest=DEFAULT) as calls:
                yield root, calls
            self.assertEqual((root / "CorgiDesk.exe").read_bytes(), b"original")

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
