"""Exercise the release gate on real ELF objects and synthetic readelf reports."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import appimage_abi as abi
import package_linux as packaging
import appimage_offline as offline


class Policy(unittest.TestCase):
    def test_needs_not_exports_or_lexical_order(self):
        report = """Version definition section '.gnu.version_d' contains 1 entry:
  0x001c: Rev: 1 Flags: none Index: 2 Cnt: 1 Name: GLIBC_2.40
Version needs section '.gnu.version_r' contains 3 entries:
  0x0010:   Name: GLIBCXX_3.4.31 Flags: none Version: 5
  0x0020:   Name: GLIBC_2.9 Flags: none Version: 4
  0x0030:   Name: GLIBC_2.35 Flags: none Version: 3
"""
        self.assertEqual(abi.check_versions("ok", report), (2, 35))
        for name in ("GLIBC_2.36", "GLIBC_2.100", "GLIBC_PRIVATE", "GLIBC_ABI_DT_RELR"):
            with self.assertRaisesRegex(ValueError, name):
                abi.check_versions("bad", report.replace("GLIBC_2.35", name))

    def test_real_executable_and_plugin(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            main = root / "usr/bin/CorgiDesk"
            plugin = root / "usr/plugins/platforms/libqxcb.so"
            lib = root / "usr/lib"
            for directory in (main.parent, plugin.parent, lib):
                directory.mkdir(parents=True)
            def compile_c(path, body, *extra):
                subprocess.run(["cc", "-x", "c", "-", "-o", path, *extra], input=body, text=True, check=True)

            compile_c(main, "int main(void) { return 0; }")
            compile_c(plugin, "int plugin(void) { return 1; }", "-shared", "-fPIC", "-Wl,--no-as-needed", "-lc")
            abi.audit(root)
            shutil.copyfile(plugin, lib / "libc.so.6")
            with self.assertRaisesRegex(ValueError, "host libraries"):
                abi.audit(root)
            (lib / "libc.so.6").unlink()
            compile_c(plugin, "extern int missing(void); int plugin(void) { return missing(); }",
                      "-shared", "-fPIC", "-Wl,--no-as-needed", "-lc")
            with self.assertRaisesRegex(ValueError, "undefined symbol"):
                abi.audit(root)
            compile_c(plugin, "int plugin(void) { return 2; }", "-shared", "-fPIC", "-Wl,--no-as-needed", "-lz")
            with self.assertRaisesRegex(ValueError, "missing bundled dependency libz"):
                abi.audit(root)

    @unittest.skipIf(tuple(map(int, abi.command("getconf", "GNU_LIBC_VERSION").split()[1].split("."))) < (2, 36),
                     "system glibc has no arc4random")
    def test_too_new_real_plugin(self):
        # Ubuntu 24.04 CI has glibc >= 2.36 and exports arc4random.
        with tempfile.TemporaryDirectory() as tmp:
            plugin = Path(tmp) / "libexpat.so.1"
            subprocess.run(["cc", "-x", "c", "-", "-o", plugin, "-shared", "-fPIC"],
                           input="#include <stdlib.h>\nunsigned test(void) { return arc4random(); }",
                           text=True, check=True)
            with self.assertRaisesRegex(ValueError, r"libexpat.so.1.*GLIBC_2.36"):
                abi.inspect(plugin)

    def test_loader_must_not_fall_back_to_host(self):
        with tempfile.TemporaryDirectory() as folder:
            lib = Path(folder)
            (lib / "libexpat.so.1").touch()
            with patch.object(abi, "command", return_value="libexpat.so.1 => /lib/libexpat.so.1 (0x1234)"):
                with self.assertRaisesRegex(ValueError, "shadowed"):
                    abi.check_loader("plugin", lib)
            with patch.object(abi, "command", return_value="libexpat.so.1 => not found"):
                with self.assertRaisesRegex(ValueError, "not found"):
                    abi.check_loader("plugin", lib)

    def test_offline_requires_isolation(self):
        with patch.object(offline.socket, "if_nameindex", return_value=[(1, "lo"), (2, "eth0")]):
            with self.assertRaisesRegex(RuntimeError, "network=none"):
                offline.smoke(None, None)

    def test_exit_timeout_and_blank_windows_fail(self):
        from unittest.mock import MagicMock
        for status, times, xid, color, message in (
                (1, [0], None, 0, "early"), (None, [0, 31], None, 0, "visible"),
                (None, [0, 29, 31], "123", 40, "30 seconds"),
                (None, [0, 1, 1.5, 31], "123", 1, "visible"),
                (None, [0, 1, 1.5], "123", 40, "Possibly blank")):
            proc = MagicMock(pid=5555)
            proc.poll.return_value = status
            with self.subTest(message=message), \
                    patch.object(offline.socket, "if_nameindex", return_value=[(1, "lo")]), \
                    patch.object(offline.os, "geteuid", return_value=1000), \
                    patch.dict(offline.os.environ, DISPLAY=":99", XAUTHORITY="/tmp/test"), \
                    patch.object(offline.subprocess, "Popen", return_value=proc), \
                    patch.object(offline.os, "killpg"), patch.object(offline.time, "sleep"), \
                    patch.object(offline.time, "monotonic", side_effect=times), \
                    patch.object(offline, "window", return_value=xid), \
                    patch.object(offline, "run", side_effect=["", str(color), "0.12", "", "1", "0"]), \
                    self.assertRaisesRegex((RuntimeError, TimeoutError), message):
                offline.smoke(Path(__file__), Path("unused.png"))

    def test_runtime_and_builder_guards(self):
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            packaging.release(Path(__file__), None, None)
        with patch.object(packaging.platform, "freedesktop_os_release",
                          return_value={"ID": "debian", "VERSION_ID": "12"}):
            with self.assertRaisesRegex(ValueError, "ubuntu"):
                packaging.component("appimage", None)


if __name__ == "__main__":
    unittest.main()
