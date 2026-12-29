# SPDX-License-Identifier: GPL-2.0-or-later
"""What `make` puts into dist/: complete, and nothing that people do not need.
And what `make clean` removes."""
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
BUILD = pathlib.Path(os.environ.get("NEO3X_BINARY") or ROOT / "build/neo3x").parent


@unittest.skipUnless(shutil.which("cmake") and (BUILD / "neo3x").is_file(), f"needs cmake and {BUILD}/neo3x")
class Distribution(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix="neo3x-dist-")
        self.addCleanup(folder.cleanup)
        self.dist = pathlib.Path(folder.name)
        subprocess.run(["cmake", "--install", str(BUILD), "--prefix", str(self.dist), "--strip"],
                       check=True, capture_output=True)

    def output(self, *command):
        return subprocess.run(command, check=True, capture_output=True, text=True, cwd="/").stdout

    def test_only_the_program_the_installer_and_the_licenses(self):
        files = {str(p.relative_to(self.dist)) for p in self.dist.rglob("*") if p.is_file()}
        installer = {f"setup/{p.name}" for p in (ROOT / "setup").iterdir() if p.is_file()}
        self.assertEqual(files, {"neo3x", "COPYING", "NOTICE"} | installer)

    def test_both_work_from_there(self):
        self.assertTrue(self.output(str(self.dist / "neo3x"), "--version").startswith("neo3x "))
        self.assertIn("usage:", self.output(sys.executable, "-I", str(self.dist / "setup/neo3x_setup.py"), "--help"))


@unittest.skipUnless(shutil.which("make"), "needs make")
class Clean(unittest.TestCase):
    def test_keeps_only_build_tmp(self):
        with tempfile.TemporaryDirectory(prefix="neo3x-clean-") as name:
            folder = pathlib.Path(name)
            for file in ("dist/neo3x", "build/neo3x", "build/.ninja_log", "build/CMakeFiles/x.o",
                         "build/tmp/machine/disk.img", "src/main.cpp"):
                (folder / file).parent.mkdir(parents=True, exist_ok=True)
                (folder / file).touch()
            environment = {k: v for k, v in os.environ.items() if k not in ("BUILD", "MAKEFLAGS", "MAKEOVERRIDES")}
            for _ in range(2):  # also when there is nothing left to remove
                subprocess.run(["make", "-C", name, "-f", str(ROOT / "Makefile"), "clean"],
                               check=True, capture_output=True, env=environment)
            files = {str(p.relative_to(folder)) for p in folder.rglob("*") if p.is_file()}
            self.assertEqual(files, {"build/tmp/machine/disk.img", "src/main.cpp"})


if __name__ == "__main__":
    unittest.main()
