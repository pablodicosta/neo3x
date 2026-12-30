# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/hooks/pre-commit leaves the checks out only when no test uses the files that change."""
import os
import pathlib
import subprocess
import tempfile
import unittest

HOOK = pathlib.Path(__file__).resolve().parents[2] / "tools/hooks/pre-commit"


class PreCommit(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix="neo3x-hook-")
        self.addCleanup(folder.cleanup)
        self.repository, programs = pathlib.Path(folder.name, "repository"), pathlib.Path(folder.name, "programs")
        self.repository.mkdir()
        programs.mkdir()
        make = programs / "make"  # says what it is asked for
        make.write_text('#!/bin/sh\necho "make $*"\n')
        make.chmod(0o755)
        # The hook runs these tests: git's own variables lead to the real repository.
        self.environment = {name: value for name, value in os.environ.items() if not name.startswith("GIT_")}
        self.environment |= {"PATH": f"{programs}:{os.environ['PATH']}", "GIT_CONFIG_GLOBAL": "/dev/null", "GIT_CONFIG_SYSTEM": "/dev/null"}
        self.git("init", "--quiet")
        for name in ("docs/PLAN.md", "README.md", "NOTICE", "src/main.cpp", "notes.txt"):
            self.write(name, f"the file {name}, before\n" * 9)
        self.git("add", ".")
        self.git("-c", "user.name=test", "-c", "user.email=test", "commit", "--quiet", "-m", "before")

    def write(self, name, text):
        path = self.repository / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)

    def run_in_repository(self, *command):
        return subprocess.run(command, cwd=self.repository, env=self.environment, check=True, capture_output=True, text=True).stdout

    def git(self, *arguments):
        self.run_in_repository("git", *arguments)

    def chosen(self):
        self.git("add", "--all")
        chosen = self.run_in_repository(str(HOOK))
        self.git("reset", "--quiet", "--hard")
        return chosen

    def test_files_that_no_test_uses(self):
        for name in ("docs/PLAN.md", "docs/a new one.txt", "README.md", "NOTICE", "COPYING", ".gitignore", ".mcp.json"):
            self.write(name, "after\n")
        self.assertEqual(self.chosen(), "no test uses these files: no checks\n")

    def test_anything_else_needs_the_checks(self):
        for name in ("src/main.cpp", "notes.txt", "Makefile", "CMakeLists.txt", "tests/kernel/expected/tail.txt",
                     "tools/hooks/pre-commit", "src/docs/table.h", "md", "PLAN.md.py"):
            with self.subTest(file=name):
                self.write("docs/PLAN.md", "after\n")
                self.write(name, "after\n")
                self.assertEqual(self.chosen(), "make check\n")

    def test_a_license_that_goes(self):
        (self.repository / "NOTICE").unlink()
        self.assertEqual(self.chosen(), "make check\n")

    def test_code_that_goes_or_becomes_a_document(self):
        self.write("docs/PLAN.md", "after\n")
        (self.repository / "src/main.cpp").unlink()
        self.assertEqual(self.chosen(), "make check\n")
        (self.repository / "src/main.cpp").rename(self.repository / "docs/main.md")
        self.assertEqual(self.chosen(), "make check\n")

    def test_no_file(self):
        self.assertEqual(self.chosen(), "make check\n")
