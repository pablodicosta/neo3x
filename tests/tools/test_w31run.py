# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/w31run.py without its VM (tests/vmtest_setup.py runs it live)."""
import pathlib
import tempfile
import unittest

import qemu
import w31run


class W31Run(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = pathlib.Path(folder.name)
        self.ini = self.folder / "drive_c/WINDOWS/SYSTEM.INI"
        self.ini.parent.mkdir(parents=True)

    def test_the_program_becomes_the_shell(self):
        self.ini.write_text("[boot]\nshell=progman.exe\nmouse.drv=mouse.drv\n")
        self.assertEqual(w31run.shell_ini(self.folder, "START.EXE"), "[boot]\nshell=START.EXE\nmouse.drv=mouse.drv\n")
        self.ini.write_text("[boot]\n")
        with self.assertRaises(qemu.QemuError):
            w31run.shell_ini(self.folder, "START.EXE")

    def test_results_of_several_programs(self):
        text = f"noise\r\n== A.EXE\r\none\r\n = two\r\n== B.EXE\r\n== C.EXE\r\nthree\r\n{w31run.DONE}\r\n"
        self.assertEqual(w31run.split_results(text), {"A.EXE": "one\n = two\n", "B.EXE": "", "C.EXE": "three\n"})

    def test_each_program_gets_its_own_session(self):
        lines = w31run.autoexec(["A.EXE", "B.EXE"]).splitlines()
        self.assertEqual(lines.count("WIN /S"), 2)
        self.assertLess(lines.index("ECHO == A.EXE>COM1"),
                        lines.index("COPY A:\\INI\\1.INI C:\\WINDOWS\\SYSTEM.INI >NUL"))
        self.assertEqual(lines[-1], f"ECHO {w31run.DONE}>COM1")


if __name__ == "__main__":
    unittest.main()
