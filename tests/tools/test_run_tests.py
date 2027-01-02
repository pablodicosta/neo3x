# SPDX-License-Identifier: GPL-2.0-or-later
"""The tests are spread over processes, and none gets lost."""
import unittest

import run_tests


class Some:
    """Stands in for a test."""
    def __init__(self, number):
        self.number = number

    def id(self):
        return f"test_{self.number}"


class Together(Some):
    TOGETHER = True


class Parts(unittest.TestCase):
    def test_each_test_runs_once(self):
        for count in (1, run_tests.LARGEST_PART, run_tests.LARGEST_PART + 1, 50):
            parts = run_tests.parts_of([Some(number) for number in range(count)], vm=False)
            self.assertEqual(sorted(name for part in parts for name in part), sorted(f"test_{number}" for number in range(count)))
            self.assertLessEqual(max(map(len, parts)), run_tests.LARGEST_PART)

    def test_with_the_real_windows_each_is_alone_unless_they_belong_together(self):
        for kind, parts in ((Some, 7), (Together, 1)):
            self.assertEqual(len(run_tests.parts_of([kind(number) for number in range(7)], vm=True)), parts)

    def test_a_test_that_did_not_run_is_a_failure(self):
        for code, output, good in ((0, "Ran 2 tests in 0.1s\n\nOK\n", True), (1, "Ran 2 tests in 0.1s\n", False), (0, "Ran 1 test in 0.1s\n", False),
                                   (5, "Ran 0 tests in 0.0s\n", False), (-11, "", False), (0, "", False)):
            with self.subTest(code=code, output=output):
                self.assertEqual(run_tests.outcome(["a", "b"], code, output)[0], good)

    def test_the_installer_only_on_request(self):
        kind = type("Installer", (Some,), {"ONLY_WITH": "install"})
        self.assertEqual(len(run_tests.needed([kind(1), Some(2)], True, {})[0]), 2)
        chosen, left_out = run_tests.needed([kind(1), Some(2)], False, {})
        self.assertEqual((len(chosen), len(left_out)), (1, 1))

    def test_some_only_when_their_files_changed(self):
        kind = type("Tool", (Some,), {"WHEN_CHANGED": ("tools/refvm.py",), "__module__": __name__})
        self.assertEqual(len(run_tests.needed([kind(1)], False, {})[0]), 1)
        self.assertEqual(run_tests.needed([kind(1)], False, {"Tool": run_tests.state_of(kind)})[0], [])
        self.assertEqual(len(run_tests.needed([kind(1)], False, {"Tool": "another state"})[0]), 1)

    def test_the_real_ones_are_all_found(self):
        names = [test.id() for test in run_tests.all_tests(False)]
        self.assertIn(self.id(), names)
        self.assertEqual(len(names), len(set(names)))
