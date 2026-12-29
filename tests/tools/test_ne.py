# SPDX-License-Identifier: GPL-2.0-or-later
import struct
import unittest

import ne


def text(value):
    return bytes([len(value)]) + value.encode()


def library():
    """A small NE file: a code segment with relocations and a data segment."""
    header = 0x40
    entry_table = (b"\x02\x01" + b"\x01\x10\x00" + b"\x01\x20\x00"  # 1, 2: fixed, segment 1
                   + b"\x01\x00"  # 3: unused
                   + b"\x01\xff" + b"\x01\xcd\x3f\x02\x34\x12"  # 4: movable, segment 2
                   + b"\x01\xfe" + b"\x01\x08\x00" + b"\x00")  # 5: a constant
    resident = text("TINY") + b"\0\0" + text("FIRST") + b"\1\0" + b"\0"
    others = text("A small library") + b"\0\0" + text("SECOND") + b"\2\0" + b"\0"
    imported = b"\0" + text("KERNEL") + text("Other")
    parts, at = {}, 0x40
    for name, data in (("segments", bytes(16)), ("resident", resident), ("modules", struct.pack("<HH", 1, 8)),
                       ("imported", imported), ("entries", entry_table), ("others", others)):
        parts[name] = (at, data)
        at += len(data)
    relocations = [(3, 1, 0x02, 1, 91), (5, 2, 0x06, 2, 1), (3, 0, 0x0A, 2, 0), (3, 5, 0x0E, 1, 4), (0, 3, 0x12, 6, 0)]
    code = bytes(range(32))
    code_at = 0x200
    segments = (struct.pack("<HHHH", code_at >> 4, len(code), 0x100, len(code)) + struct.pack("<HHHH", 0, 0, 1, 64))
    parts["segments"] = (0x40, segments)
    h = bytearray(0x40)
    h[0:2] = b"NE"
    struct.pack_into("<H", h, 0x04, parts["entries"][0])
    struct.pack_into("<HH", h, 0x0C, 0x8001, 2)
    struct.pack_into("<HHHH", h, 0x14, 0x1C, 1, 0, 0)
    struct.pack_into("<HH", h, 0x1C, 2, 2)
    struct.pack_into("<HHHHH", h, 0x22, parts["segments"][0], 0, parts["resident"][0], parts["modules"][0],
                     parts["imported"][0])
    struct.pack_into("<I", h, 0x2C, header + parts["others"][0])
    struct.pack_into("<H", h, 0x32, 4)
    struct.pack_into("<H", h, 0x3E, 0x30A)
    mz = bytearray(header)
    mz[0:2] = b"MZ"
    struct.pack_into("<I", mz, 0x3C, header)
    file = bytes(mz + h) + b"".join(data for _, data in parts.values())
    return (file.ljust(code_at, b"\0") + code + struct.pack("<H", len(relocations))
            + b"".join(struct.pack("<BBHHH", *r) for r in relocations))


class Reading(unittest.TestCase):
    def setUp(self):
        self.file = ne.NeFile(library())

    def test_header(self):
        self.assertEqual((self.file.name, self.file.expected_version, self.file.data_segment), ("TINY", 0x30A, 2))
        self.assertEqual((self.file.start_segment, self.file.start_ip), (1, 0x1C))
        self.assertEqual(self.file.modules, ["KERNEL", "OTHER"])

    def test_exports(self):
        self.assertEqual(self.file.names(), {1: "FIRST", 2: "SECOND"})
        self.assertEqual(self.file.entries(), {1: (1, 0x10), 2: (1, 0x20), 4: (2, 0x1234), 5: (0xFE, 8)})

    def test_segments(self):
        self.assertEqual(self.file.segment_data(1), bytes(range(32)))
        self.assertEqual(self.file.segment_data(2), b"", "a segment without data in the file")

    def test_relocations_and_imports(self):
        found = list(self.file.relocations(1))
        self.assertEqual([r.target for r in found], [ne.BY_ORDINAL, ne.BY_NAME, ne.INTERNAL, ne.BY_ORDINAL, ne.OSFIXUP])
        self.assertEqual([r.additive for r in found], [False, False, False, True, False])
        self.assertEqual(self.file.imports(), {"KERNEL": {91, 4}, "OTHER": {"KERNEL"}})

    def test_other_files_are_refused(self):
        for data in (b"", b"MZ" + bytes(100), b"ZM" + bytes(100)):
            with self.assertRaises(ne.NotNe):
                ne.NeFile(data)


if __name__ == "__main__":
    unittest.main()
