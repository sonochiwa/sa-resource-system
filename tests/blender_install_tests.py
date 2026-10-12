"""Check that installed-extension verification cannot pass without running tests."""

import unittest

from blender_install import checked_test_count


class InstalledResultTests(unittest.TestCase):
    marker = "INSTALLED ADDON CHECKED: isolated/repository/resource_system\n"

    def test_loaded_module_without_tests_is_rejected(self):
        with self.assertRaises(RuntimeError):
            checked_test_count(self.marker + "Blender quit\n", "suite")

    def test_empty_suite_is_rejected(self):
        with self.assertRaises(RuntimeError):
            checked_test_count(self.marker + "Ran 0 tests in 0.000s\n\nOK\n", "suite")

    def test_failed_suite_with_unrelated_ok_line_is_rejected(self):
        log = "OK\n" + self.marker + "Ran 3 tests in 0.123s\n\nFAILED (failures=1)\n"
        with self.assertRaises(RuntimeError):
            checked_test_count(log, "suite")

    def test_source_module_is_rejected(self):
        with self.assertRaises(RuntimeError):
            checked_test_count("Ran 3 tests in 0.123s\n\nOK\n", "suite")

    def test_multiple_results_are_rejected(self):
        log = self.marker + "Ran 3 tests in 0.123s\n\nOK\n" * 2
        with self.assertRaises(RuntimeError):
            checked_test_count(log, "suite")

    def test_success_reports_the_actual_count(self):
        for count, label in ((1, "test"), (21, "tests")):
            with self.subTest(count=count):
                log = self.marker + f"Ran {count} {label} in 0.123s\n\nOK\nBlender quit\n"
                self.assertEqual(checked_test_count(log, "suite"), count)


if __name__ == "__main__":
    unittest.main()
