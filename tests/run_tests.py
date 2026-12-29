# SPDX-License-Identifier: GPL-2.0-or-later
"""Runs the Python tests of neo3x: every tests/test_*.py and setup/test_*.py.

Tests that need software or files that are not present (QEMU, a Windows 3.1
installation, ...) skip themselves with a reason."""
import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent


def main():
    sys.path[:0] = [str(ROOT / "setup"), str(ROOT / "tools"), str(ROOT / "tests")]
    loader = unittest.TestLoader()
    suite = unittest.TestSuite()
    for folder in ("tests", "setup", "tools"):
        directory = ROOT / folder
        if directory.is_dir():
            suite.addTests(loader.discover(str(directory), pattern="test_*.py", top_level_dir=str(directory)))
    result = unittest.TextTestRunner(verbosity=1).run(suite)
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    sys.exit(main())
