# SPDX-License-Identifier: GPL-2.0-or-later
import contextlib
import io
import pathlib
import struct
import tempfile
import unittest

import w31probe

LDT = 0x1000


class Memory:
    """A piece of a running Windows: descriptors, module tables, a task."""

    def __init__(self):
        self.data = bytearray(0x20000)

    def segment(self, selector, base, limit, access):
        struct.pack_into("<II", self.data, LDT + (selector & ~7), limit | (base & 0xFFFF) << 16,
                         base >> 16 | access << 8)

    def module(self, selector, base, name, following, handles, start=(0, 0)):
        self.segment(selector, base, 0xFF, 0xF3)
        self.data[base:base + 2] = b"NE"
        for offset, value in ((6, following), (0x14, start[1]), (0x16, start[0]), (0x1C, len(handles)), (0x22, 0x40),
                              (0x26, 0x80)):
            struct.pack_into("<H", self.data, base + offset, value)
        for i, handle in enumerate(handles):
            struct.pack_into("<H", self.data, base + 0x40 + 10 * i + 8, handle)
        self.data[base + 0x80:base + 0x81 + len(name)] = bytes([len(name)]) + name.encode()

    def map(self):
        return w31probe.Map(bytes(self.data), LDT)


def two_modules():
    memory = Memory()
    memory.module(0x37F, 0x8000, "KERNEL", 0x317, [0x386])
    memory.module(0x317, 0x9000, "USER", 0, [0x6F7, 0xA26], start=(1, 0x12))
    memory.segment(0x8B7, 0xA000, 0x1FF, 0xF3)
    memory.data[0xA0F2:0xA0FC] = b"PROGMAN\0TD"
    return memory


class Mapping(unittest.TestCase):
    def test_modules_in_load_order_with_their_segments(self):
        windows = two_modules().map()
        self.assertEqual(list(windows.modules), ["KERNEL", "USER"])
        self.assertEqual(windows.modules["USER"], (0x317, [0x6F7, 0xA27]), "a movable segment's handle is even")
        self.assertEqual(windows.starts, {"USER": (0x6F7, 0x12)})
        self.assertEqual(windows.segment(0xA27), ("USER", 2))
        self.assertIsNone(windows.segment(0x999))

    def test_tasks(self):
        self.assertEqual(two_modules().map().tasks, {0x8B7: "PROGMAN"})


LOG = """\
C 0 start:USER 027f 0f00 0387 0123 0001 0002 0003 0004 0005 0006 0007 0a27 0000 0000
R 0 0419 0000 0000 0000 0a27 0000 0f04
C 1 SignalProc 0687 0f00 0387 0123 0001 0002 0003 0004 0005 0006 0007 0a27 0000 0000 0000 0000 0040 0c67
C 2 GLOBALLOCK.18 0687 0f00 06f7 0123 0001 0002 0003 0004 0005 0006 0007 0a27 0000 0000
X 06f7 0010 fa 00 0000 5
X 06f7 0020 cd 21 2500 2
X 0999 0020 cd 2f 1684 1
M 06f7 0010 0a27 E r 7 0 0
M 06f7 0018 0a27 E r 3 0 0
"""


class Report(unittest.TestCase):
    def setUp(self):
        with tempfile.TemporaryDirectory() as folder:
            log = pathlib.Path(folder) / "log.txt"
            log.write_text(LOG)
            self.calls = w31probe.read_calls(log)
            shown = io.StringIO()
            with contextlib.redirect_stdout(shown):
                w31probe.summarize(log, [two_modules().map()])
        self.report = shown.getvalue()

    def test_calls_get_their_results(self):
        self.assertEqual([c.name for c in self.calls], ["start:USER", "SignalProc", "GLOBALLOCK.18"])
        self.assertEqual(self.calls[0].result["ax"], 0x419)
        self.assertIsNone(self.calls[1].result)
        self.assertEqual(self.calls[1].words, [0, 0, 0, 0x40, 0xC67])

    def test_starts_and_calls_back(self):
        self.assertRegex(self.report, r"USER +AX=0001 BX=0002 .* returns AX=0419")
        self.assertIn("SignalProc      0000 0000 0000 0040 0C67 -> -", self.report)

    def test_instructions_by_module(self):
        self.assertIn("USER: CLI 5, INT 21/25 2", self.report)
        self.assertIn("?: INT 2F/1684 1", self.report)

    def test_accesses_are_added_up(self):
        self.assertIn("a local handle's entry: USER reads 0, 10 times, at 1:0010 1:0018", self.report)
        self.assertIn("USER: GLOBALLOCK.18 1", self.report)


if __name__ == "__main__":
    unittest.main()
