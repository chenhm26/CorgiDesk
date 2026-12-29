"""Test Windows process and preference-file races without starting the viewer."""
from contextlib import ExitStack
import unittest
from unittest.mock import Mock, patch

import ui_smoke
import ui_viewer


class ViewerProcessTest(unittest.TestCase):
    def setUp(self):
        self.proc = ui_viewer.PrivateViewer.__new__(ui_viewer.PrivateViewer)
        self.proc.handle, self.proc.code = 123, None
        patches = ExitStack()
        self.addCleanup(patches.close)
        self.kernel = patches.enter_context(patch.object(ui_viewer, "kernel"))
        patches.enter_context(patch.object(ui_viewer.c, "get_last_error", return_value=5))
        self.kernel.TerminateProcess.return_value = False

    def test_exit_during_cleanup_preserves_timeout(self):
        self.kernel.WaitForSingleObject.side_effect = [0x102, 0x102, 0]
        with self.assertRaises(TimeoutError):
            try:
                self.proc.wait(4)
            finally:
                if self.proc.poll() is None:
                    self.proc.kill()
        self.assertEqual(self.proc.poll(), 0)
        self.kernel.CloseHandle.assert_called_once_with(123)

    def test_access_denied_for_a_live_process_is_reported(self):
        self.kernel.WaitForSingleObject.return_value = 0x102
        with self.assertRaises(PermissionError):
            self.proc.kill()
        self.kernel.CloseHandle.assert_not_called()

    def test_invalid_wait_is_not_a_timeout(self):
        self.kernel.WaitForSingleObject.return_value = -1
        with self.assertRaises(PermissionError):
            self.proc.wait(4)

    def test_poll_reports_wait_failure(self):
        self.kernel.WaitForSingleObject.return_value = -1
        with self.assertRaises(PermissionError):
            self.proc.poll()


class PreferenceReadTest(unittest.TestCase):
    def test_busy_then_previous_value_cannot_satisfy_change(self):
        prefs = Mock()
        prefs.read_text.side_effect = [PermissionError(13, "Busy"), "Chimes=0\n", "Chimes=1\n"]
        with patch.object(ui_smoke.time, "sleep"):
            ui_smoke.wait_for_chimes(prefs, True)
        self.assertEqual(prefs.read_text.call_count, 3)

    def test_permanent_access_error_remains_visible(self):
        prefs = Mock()
        prefs.read_text.side_effect = PermissionError(13, "Busy")
        with patch.object(ui_smoke, "time") as clock:
            clock.monotonic.side_effect = [0, 0, 1, 8]
            with self.assertRaisesRegex(PermissionError, "Busy"):
                ui_smoke.wait_for_chimes(prefs, False)
        self.assertEqual(prefs.read_text.call_count, 2)

    def test_unchanged_value_times_out_even_after_a_lock(self):
        prefs = Mock()
        prefs.read_text.side_effect = [PermissionError(13, "Busy"), "Chimes=1\n"]
        with patch.object(ui_smoke, "time") as clock:
            clock.monotonic.side_effect = [0, 0, 1, 8]
            with self.assertRaises(TimeoutError):
                ui_smoke.wait_for_chimes(prefs, False)


if __name__ == "__main__":
    unittest.main()
