# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/run_checks.py runs every part, and lists at the end what failed."""
import sys
import unittest

import run_checks


def part(text, code):
    return [sys.executable, "-I", "-c", f"import sys; print({text!r}); sys.exit({code})"]


class RunChecks(unittest.TestCase):
    def run_parts(self, parts):
        lines = []
        return run_checks.run(parts, lines.append), lines

    def test_all_parts_run_after_one_that_failed(self):
        code, lines = self.run_parts({
            "lint": part("lint rules: ok\nlint cpp: 1 problem(s)\n  src/a.cpp:5:1: not used [x]", 1),
            "tests": part("ran\nFAIL: test_one (a.B.test_one)\nbecause\nERROR: test_two (a.B.test_two)", 1),
            "others": part("fine", 0)})
        self.assertEqual(code, 1)
        self.assertIn("fine", lines, "the last part has run, too")
        self.assertEqual(lines[lines.index(""):], [
            "", "lint: FAILED", "    lint cpp: 1 problem(s)", "    src/a.cpp:5:1: not used [x]",
            "tests: FAILED", "    FAIL: test_one (a.B.test_one)", "    ERROR: test_two (a.B.test_two)", "others: passed"])

    def test_a_part_that_fails_without_a_word(self):
        code, lines = self.run_parts({"tests": part("something else", 3)})
        self.assertEqual((code, lines[-2:]), (1, ["tests: FAILED", "    it ended with the code 3"]))

    def test_all_passed(self):
        code, lines = self.run_parts({"lint": part("lint cpp: ok", 0), "tests": part("FAIL is only a word here", 0)})
        self.assertEqual((code, lines[-2:]), (0, ["lint: passed", "tests: passed"]))

    def test_the_vm_tests_are_a_part_of_the_milestone_only(self):
        fast, all_of_them = (run_checks.parts_of("build", vm) for vm in (False, True))
        self.assertEqual(set(all_of_them) - set(fast), {"VM tests"})
        self.assertTrue(all("--strict" in command for name, command in all_of_them.items() if "Python" in name or "VM" in name))
