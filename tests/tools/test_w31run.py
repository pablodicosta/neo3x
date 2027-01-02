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

    def test_enhanced_mode(self):
        lines = w31run.autoexec(["A.EXE"], enhanced=True).splitlines()
        self.assertIn("WIN /3", lines)
        self.assertNotIn("WIN /S", lines)
        with self.assertRaisesRegex(qemu.QemuError, "needs MS-DOS"):
            w31run.run(self.folder, [], enhanced=True)

    def test_programs_that_do_not_fit_on_one_floppy(self):
        def file(name, size):
            path = self.folder / name
            path.write_bytes(bytes(size))
            return path
        room = w31run.FLOPPY_ROOM
        small, large, other, shared = (file("A.EXE", 1000), file("B.EXE", room // 2), file("C.EXE", room // 4), file("D.DLL", room // 4))
        self.assertEqual(w31run.floppies([small, other], [shared], {}), [[small, other]])
        self.assertEqual(w31run.floppies([small, other, large], [shared], {}), [[small, other], [large]])
        self.assertEqual(w31run.floppies([other, large, small], [shared], {}), [[other, small], [large]], "those that fit fill the first one")
        self.assertEqual(w31run.floppies([small, other], [], {"A.EXE": [large], "C.EXE": [large]}), [[small], [other]], "with their own files")

    def test_results_of_several_programs(self):
        text = (f"noise\r\n@keys 1E\r\n== A.EXE\r\none\r\n = two\r\n@mouse 1 1\r\n@keys 57 D7\r\n== B.EXE\r\n"
                f"== C.EXE\r\nthree\r\n{w31run.DONE}\r\n")
        self.assertEqual(w31run.split_results(text), {"A.EXE": "one\n = two\n", "B.EXE": "", "C.EXE": "three\n"})

    def test_what_a_program_says_is_not_the_result_of_another(self):
        said = f"== {w31run.SAID}\r\n"
        text = f"{said}\r\n== A.EXE\r\none\r\n{said}a text\r\nwithout an end\r\n== B.EXE\r\ntwo\r\n{w31run.DONE}\r\n"
        self.assertEqual(w31run.split_results(text), {"A.EXE": "one\n", "B.EXE": "two\n"})
        lines = w31run.autoexec(["A.EXE"]).splitlines()
        self.assertEqual([line for line in lines if line.startswith("ECHO")], [
            f"ECHO == {w31run.SAID}>COM1", "ECHO.>COM1", "ECHO == A.EXE>COM1", f"ECHO {w31run.DONE}>COM1"])

    def test_each_program_gets_its_own_session(self):
        lines = w31run.autoexec(["A.EXE", "B.EXE"]).splitlines()
        self.assertEqual(lines.count("WIN /S"), 2)
        self.assertLess(lines.index("ECHO == A.EXE>COM1"),
                        lines.index("COPY A:\\INI\\1.INI C:\\WINDOWS\\SYSTEM.INI >NUL"))
        self.assertEqual(lines[-1], f"ECHO {w31run.DONE}>COM1")

    def test_files_that_replace_those_of_windows_for_one_program(self):
        lines = w31run.autoexec(["A.EXE", "B.EXE"], {"B.EXE": ["USER.EXE"]}).splitlines()
        first, second = (number for number, line in enumerate(lines) if line == "WIN /S")
        saved, replaced, restored = (lines.index(line) for line in (
            "COPY C:\\WINDOWS\\SYSTEM\\USER.EXE C:\\SAVED >NUL", "COPY A:\\SYS1\\USER.EXE C:\\WINDOWS\\SYSTEM >NUL",
            "COPY C:\\SAVED\\USER.EXE C:\\WINDOWS\\SYSTEM >NUL"))
        self.assertTrue(first < saved < replaced < second < restored)

    def test_input_that_a_program_asks_for(self):
        def key(number, down):
            return {"type": "key", "data": {"down": down, "key": {"type": "number", "data": number}}}
        self.assertEqual(w31run.input_events("@keys 1E 9E E048 E0C8"),
                         [key(0x1E, True), key(0x1E, False), key(0xC8, True), key(0xC8, False)])
        self.assertEqual(w31run.input_events("@mouse 5 -3"), [
            {"type": "rel", "data": {"axis": "x", "value": 5}}, {"type": "rel", "data": {"axis": "y", "value": -3}}])
        self.assertEqual([event["data"] for event in w31run.input_events("@buttons 2")], [
            {"down": False, "button": "left"}, {"down": True, "button": "right"}, {"down": False, "button": "middle"}])
        with self.assertRaises(qemu.QemuError):
            w31run.input_events("@wheel 1")

    def test_what_a_program_asks_for_in_words(self):
        self.assertEqual(w31run.steps("@picture menu"), ["@picture menu"])
        self.assertEqual(w31run.steps("@type aB "), ["@keys 1E 9E 2A 30 B0 AA 39 B9"])
        self.assertEqual(w31run.steps("@press alt-f enter"), ["@keys 38 21 A1 B8 1C 9C"])
        self.assertEqual(w31run.steps("@click"), ["@buttons 1", "@buttons 0"])
        # In steps of up to 4 pixels: Windows makes faster movements longer.
        self.assertEqual(w31run.steps("@drag 9 -3"), [
            "@buttons 1", "@mouse 3 -1", "@mouse 3 -1", "@mouse 3 -1", "@buttons 0"])


if __name__ == "__main__":
    unittest.main()
