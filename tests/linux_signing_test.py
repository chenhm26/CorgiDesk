"""Exercise the Linux alias with a disposable GPG identity and synthetic files, never release keys."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import package_test
import package
import verify_release


class TestSigning(unittest.TestCase):
    def test_signed_alias(self):
        with tempfile.TemporaryDirectory() as home, patch.dict(os.environ, GNUPGHOME=home), \
                patch.object(package, "TAG", "CorgiDesk-v0.14.0-beta.34"), \
                patch.object(package, "VERSION", "0.14.0-beta.34"):
            gpg = ["gpg", "--no-options", "--batch"]
            try:
                subprocess.run(gpg + ["--pinentry-mode", "loopback", "--passphrase-fd", "0", "--quick-generate-key",
                                      "CorgiDesk Release", "ed25519", "sign", "1d"], input=b"\n", check=True)
                listing = subprocess.check_output(gpg + ["--with-colons", "--list-secret-keys"], text=True)
                fp = next(row.split(":")[9] for row in listing.splitlines() if row.startswith("fpr:"))
                fixture = package_test.LinuxReleaseTests()
                self.addCleanup(fixture.doCleanups)
                fixture.setUp()
                folder = fixture.root
                package.stage_linux(folder, fixture.linux)
                package.stage_public_key(folder, fp)
                name = verify_release.LINUX_MANIFEST
                package.sign_manifest(folder, fp, name)
                self.assertEqual(len((folder / name).read_bytes().splitlines()), 3)
                self.assertEqual(verify_release.verify_linux(folder, fp), fixture.downloads)
                alias = fixture.alias
                self.assertEqual(verify_release.verify_linux(folder, fp, only=alias), [alias])
                with self.assertRaises((ValueError, subprocess.CalledProcessError)):
                    verify_release.verify_linux(folder, "0" * 40, only=alias)
                (folder / alias).write_bytes(b"tampered")
                with self.assertRaisesRegex(ValueError, "SHA-256"):
                    verify_release.verify_linux(folder, fp, only=alias)
                (folder / name).write_bytes((folder / name).read_bytes() + b"\n")
                with self.assertRaises(subprocess.CalledProcessError):
                    verify_release.verify_linux(folder, fp, only=fixture.names[1])
            finally:
                subprocess.run(["gpgconf", "--kill", "gpg-agent"], check=False)


if __name__ == "__main__":
    unittest.main()
