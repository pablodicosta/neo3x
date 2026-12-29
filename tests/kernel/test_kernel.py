# SPDX-License-Identifier: GPL-2.0-or-later
"""Runs the test programs on neo3x: each has to write what it wrote on the
original KRNL386 (expected/), whatever moves in memory meanwhile."""
import difflib
import pathlib
import shutil
import tempfile
import unittest

import programs


@unittest.skipUnless(shutil.which("nasm"), "needs nasm")
@unittest.skipUnless(programs.NEO3X.is_file(), f"{programs.NEO3X} is not built")
class ProgramsOnNeo3x(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory(prefix="neo3x-kernel-tests-")
        cls.addClassCleanup(folder.cleanup)
        cls.folder = pathlib.Path(folder.name)
        cls.programs, cls.files = programs.assemble(cls.folder)

    def machine(self, name):
        machine = pathlib.Path(tempfile.mkdtemp(prefix=f"{name}-", dir=self.folder))
        programs.make_machine(machine, [*self.files, self.programs.get(name, self.programs["start"])])
        return machine

    def check(self, *options):
        for name, program in self.programs.items():
            with self.subTest(program=name):
                written, said = programs.run(self.machine(name), program, options=options)
                difference = "\n".join(difflib.unified_diff(
                    programs.expected(name).splitlines(), written.splitlines(), "original", "neo3x", n=2, lineterm=""))
                self.assertFalse(difference, f"{difference}\n{said}")
                self.assertTrue(said.startswith("exit code 0\n"), said)

    def test_same_results_as_the_original(self):
        self.check()

    def test_same_results_while_all_memory_moves(self):
        self.check("--move-memory")

    def test_programs_that_cannot_start(self):
        machine = self.machine("start")
        windows = machine / "drive_c/WINDOWS"
        for name, error in (("NOTHERE.EXE", "error 2"), ("WIN.INI", "error 20"), ("LIBBAD.DLL", "is a library")):
            _, said = programs.run(machine, windows / name)
            self.assertTrue(said.startswith("exit code 1\n"), said)
            self.assertIn(error, said)

    def test_a_program_that_waits_for_ever_is_reported(self):
        """There is nothing yet that could wake it."""
        machine = self.machine("start")
        written, said = programs.run(machine, machine / "drive_c/WINDOWS/WAITS.EXE")
        self.assertEqual(written, "it waits\n")
        self.assertTrue(said.startswith("exit code 1\n"), said)
        self.assertIn("every task waits", said)


if __name__ == "__main__":
    unittest.main()
