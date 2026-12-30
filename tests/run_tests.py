# SPDX-License-Identifier: GPL-2.0-or-later
"""Runs the Python tests of neo3x.

    run_tests.py        the fast tests: every test_*.py under tests/
    run_tests.py --vm   the tests that boot virtual machines: vmtest_*.py

tests/setup and tests/tools hold the unit tests of setup/ and tools/; the
modules under test are importable by name.
    --strict            a skipped test fails the run (make check, make milestone)

Tests that need software or files that are not present (QEMU, a Windows 3.1
installation, ...) skip themselves with a reason, and the reasons are listed."""
import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent


def main():
    sys.path[:0] = [str(ROOT / "setup"), str(ROOT / "tools"), str(ROOT / "tests")]
    vm = "--vm" in sys.argv[1:]
    pattern = "vmtest_*.py" if vm else "test_*.py"
    loader = unittest.TestLoader()
    suite = unittest.TestSuite()
    tests = ROOT / "tests"
    for directory in [tests] + sorted(p for p in tests.iterdir() if p.is_dir() and p.name != "__pycache__"):
        suite.addTests(loader.discover(str(directory), pattern=pattern, top_level_dir=str(directory)))
    result = unittest.TextTestRunner(verbosity=2 if vm else 1).run(suite)
    for test, reason in result.skipped:
        print(f"SKIPPED {test.id()}: {reason}", file=sys.stderr)
    if not result.wasSuccessful() or ("--strict" in sys.argv[1:] and result.skipped):
        return 1
    return 0 if result.testsRun else 5


if __name__ == "__main__":
    sys.exit(main())
