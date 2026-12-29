# SPDX-License-Identifier: GPL-2.0-or-later
"""Runs the test programs on neo3x: each has to write what it wrote on the
original KRNL386 (expected/), whatever moves in memory meanwhile."""
import difflib
import pathlib
import shutil
import struct
import subprocess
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

    def why_not_started(self, machine, program):
        """What neo3x says, without "cannot start NAME: "."""
        done = subprocess.run([str(programs.NEO3X), "--machine", str(machine), "--program", program],
                              capture_output=True, text=True, timeout=30)
        start = f"neo3x: cannot start {program}: "
        self.assertEqual((done.returncode, done.stderr[:len(start)]), (1, start), done.stderr)
        return done.stderr[len(start):]

    def test_the_reason_why_a_file_is_not_found(self):
        machine = self.machine("start")
        drive_c = machine / "drive_c"
        for program, reason in (
                (r"C:\WINDOWS\NAME.EXE", f"there is no such file (on Linux: {drive_c}/WINDOWS/NAME.EXE)"),
                ("NAME.EXE", f"there is no file C:\\WINDOWS\\NAME.EXE (on Linux: {drive_c}/WINDOWS/NAME.EXE), "
                             r"and none of that name in C:\WINDOWS or C:\WINDOWS\SYSTEM"),
                (r"C:\NO\X.EXE", rf"a folder in C:\NO\X.EXE does not exist (on Linux: {drive_c}/NO)"),
                (r"D:\X.EXE", "there is no drive D:, only C:"),
                (r"C:\WINDOWS", r"C:\WINDOWS is a folder")):
            self.assertIn(reason, self.why_not_started(machine, program))
        for program in ("C:WINDOWSSTART.EXE", "/home/START.EXE"):  # a path without quotes, and one of Linux
            self.assertIn("in single quotes", self.why_not_started(machine, program))

    def test_the_reason_why_a_file_is_refused(self):
        machine = self.machine("start")
        windows = machine / "drive_c/WINDOWS"
        good = self.programs["start"].read_bytes()
        header = struct.unpack_from("<I", good, 0x3c)[0]

        def changed(at, data):
            return good[:at] + data + good[at + len(data):]

        for content, reason in (
                (b"", "it is not a Windows program"),
                (b"[windows]\r\n" * 20, "it is not a Windows program"),
                (changed(0x18, b"\x1c\0"), "it is a DOS program"),
                (changed(header, b"PE"), "it is a program for 32-bit Windows"),
                (changed(header, b"LE"), "it is a virtual device driver"),
                (changed(header + 0x0d, bytes([good[header + 0x0d] | 0x20])), "marked as faulty"),
                (good[:len(good) - 16], "cannot be loaded: the file ends before it does")):
            (windows / "CHANGED.EXE").write_bytes(content)
            with self.subTest(reason=reason):
                self.assertIn(reason, self.why_not_started(machine, "CHANGED.EXE"))

    def test_the_library_that_is_missing_is_named(self):
        machine = self.machine("start")
        windows = machine / "drive_c/WINDOWS"
        (windows / "LIBONE.DLL").unlink()
        self.assertIn("it needs the library LIBONE.DLL, which is not in C:\\WINDOWS or C:\\WINDOWS\\SYSTEM",
                      self.why_not_started(machine, "BROKEN.EXE"))
        shutil.copy(windows / "LIBMISS.DLL", windows / "LIBONE.DLL")
        self.assertIn("it needs C:\\WINDOWS\\LIBONE.DLL, which cannot be loaded: it needs the library MISSING.DLL",
                      self.why_not_started(machine, "BROKEN.EXE"))
        program = (windows / "BROKEN.EXE").read_bytes()
        (windows / "DRAWS.EXE").write_bytes(program.replace(b"\x06LIBONE", b"\x04USER\0\0"))
        self.assertIn("it needs USER, a part of Windows that neo3x does not start yet",
                      self.why_not_started(machine, "DRAWS.EXE"))

    def test_what_a_running_program_misses(self):
        machine = self.machine("start")
        _, said = programs.run(machine, machine / "drive_c/WINDOWS/BROKEN.EXE")
        place = r"BROKEN \(BROKEN\.EXE, segment 1 at [0-9A-F]{4}h\)"
        for message in (
                r"needs the function NOTHERE of C:\\WINDOWS\\LIBONE\.DLL, which is not there",
                r"needs the function 77 of C:\\WINDOWS\\LIBONE\.DLL, which is not there",
                place + r" called INT 31h \(DPMI\) function 0A00h, which neo3x does not have",
                place + r" called INT 21h \(DOS\) function EF00h, which neo3x does not have",
                r"BROKEN could not load NOTHERE\.EXE: there is no file C:\\WINDOWS\\NOTHERE\.EXE",
                r"BROKEN was ended: it used a hardware port.*\n +in BROKEN\.EXE, segment 1 at [0-9A-F]{4}h\n +exception 13,",
                place + r" was ended: it called a function that was missing when it was loaded"):
            self.assertRegex(said, message)

    def test_a_fault_is_described(self):
        _, said = programs.run(self.machine("faults"), self.programs["faults"])
        self.assertRegex(said, r"TASKB was ended: it used an address outside a segment.*general protection fault\)\n"
                               r" +in TASKB\.EXE, segment 1 at [0-9A-F]{4}h\n +exception 13, error code 0000 at ")

    def test_wrong_options_are_named(self):
        for options, reason in ((["--foo"], "there is no option --foo"), (["--machine"], "--machine needs a value"),
                                (["--program", "X"], "--machine DIR is missing"),
                                (["--machine", "/"], "--program PATH is missing"),
                                (["--machine", "/", "--program", "X"], "it has no folder drive_c"),
                                (["--machine", "/nothere", "--program", "X"], "there is no such folder")):
            done = subprocess.run([str(programs.NEO3X), *options], capture_output=True, text=True, timeout=30)
            self.assertEqual(done.returncode, 2)
            self.assertIn(reason, done.stderr)

    def test_a_program_that_waits_for_ever_is_reported(self):
        """There is nothing yet that could wake it."""
        machine = self.machine("start")
        written, said = programs.run(machine, machine / "drive_c/WINDOWS/WAITS.EXE")
        self.assertEqual(written, "it waits\n")
        self.assertTrue(said.startswith("exit code 1\n"), said)
        self.assertIn("every task waits for an event (WAITS), and nothing can send one", said)


if __name__ == "__main__":
    unittest.main()
