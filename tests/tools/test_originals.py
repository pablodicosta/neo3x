# SPDX-License-Identifier: GPL-2.0-or-later
"""What the original answered is recorded once, and again only when something changes."""
import pathlib
import tempfile
import types
import unittest
from unittest import mock

import originals


class Recordings(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = pathlib.Path(folder.name)
        here = mock.patch.object(originals, "FOLDER", self.folder / "originals")
        here.start()
        self.addCleanup(here.stop)
        self.machine = self.folder / "machine"
        (self.machine / "drive_c/WINDOWS").mkdir(parents=True)
        self.runs, self.answer = [], "end\n"
        self.tool = types.SimpleNamespace(__file__=__file__, run=self.run_programs)

    def run_programs(self, _machine, programs, files=(), system=None, pictures=None, **_options):
        self.runs.append([program.name for program in programs])
        if pictures:
            (pictures / "shown.ppm").write_bytes(b"P6")
        return {program.name: self.answer for program in programs}

    def program(self, name, contents):
        originals.digest.cache_clear()  # as in another process
        path = self.folder / name
        path.write_bytes(contents)
        return path

    def test_once_until_the_program_or_an_option_changes(self):
        for contents, options, runs in ((b"one", {}, 1), (b"one", {}, 1), (b"two", {}, 2), (b"two", {"enhanced": True}, 3), (b"two", {"enhanced": True}, 3)):
            found = originals.record("sessions/a", self.tool, self.machine, self.program("A.EXE", contents), **options)
            self.assertEqual((found.text, (found.folder / "shown.ppm").read_bytes(), len(self.runs)), ("end\n", b"P6", runs))

    def test_only_those_that_changed_run_again(self):
        originals.record_all("all", self.tool, self.machine, [self.program("A.EXE", b"a"), self.program("B.EXE", b"b")])
        found = originals.record_all("all", self.tool, self.machine, [self.program("A.EXE", b"a"), self.program("B.EXE", b"new")])
        self.assertEqual(self.runs, [["A.EXE", "B.EXE"], ["B.EXE"]])
        self.assertEqual(found, {"A.EXE": "end\n", "B.EXE": "end\n"})

    def test_what_is_not_good_is_measured_again(self):
        program = self.program("A.EXE", b"a")
        self.answer = "fell back to DOS"
        for answer in ("fell back to DOS", "end\n", "end\n"):
            self.assertEqual(originals.record("a", self.tool, self.machine, program, is_good=lambda text: text == "end\n").text, answer)
            self.answer = "end\n"
        self.assertEqual(len(self.runs), 2)
