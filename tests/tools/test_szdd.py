# SPDX-License-Identifier: GPL-2.0-or-later
import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent.parent / "tools"))

import szdd


def packed(size, *items):
    """items: a byte, or (place in the window, length)"""
    data = szdd.SIGNATURE + b"V" + size.to_bytes(4, "little")
    for first in range(0, len(items), 8):
        group = items[first:first + 8]
        data += bytes([sum(1 << bit for bit, item in enumerate(group) if isinstance(item, int))])
        for item in group:
            data += bytes([item]) if isinstance(item, int) else bytes([item[0] & 255, item[0] >> 4 & 0xF0 | item[1] - 3])
    return data


class Expand(unittest.TestCase):
    def test_bytes_and_repetitions(self):
        first = szdd.WINDOW - 16
        self.assertEqual(szdd.expand(packed(9, *b"abc", (first, 3), (first + 2, 3))), b"abcabccab")

    def test_a_repetition_of_what_it_writes_itself(self):
        self.assertEqual(szdd.expand(packed(11, ord("x"), (szdd.WINDOW - 16, 10))), b"x" * 11)

    def test_blanks_before_the_beginning_and_more_than_eight_items(self):
        self.assertEqual(szdd.expand(packed(13, (0, 4), *b"123456789")), b"    123456789")

    def test_other_files_and_cut_ones_are_refused(self):
        with self.assertRaisesRegex(ValueError, "not a compressed file"):
            szdd.expand(b"MZ" + bytes(20))
        with self.assertRaisesRegex(ValueError, "ends too early"):
            szdd.expand(packed(9, *b"abc"))


if __name__ == "__main__":
    unittest.main()
