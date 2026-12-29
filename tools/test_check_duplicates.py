# SPDX-License-Identifier: GPL-2.0-or-later
import pathlib
import tempfile
import unittest

import check_duplicates

try:
    check_duplicates.load_lizard()
    LIZARD = True
except check_duplicates.LizardMissing:
    LIZARD = False

FUNCTION = """\
int {name}(const int *{values}, int count, int bias)
{{
    int total = 0;
    for (int i = 0; i < count; ++i) {{
        if ({values}[i] > bias)
            total += {values}[i] - bias;
        else if ({values}[i] < -bias)
            total -= bias + {values}[i];
        else
            total += {values}[i] * 2;
    }}
    if (total > 1000)
        total = 1000;
    if (total < -1000)
        total = -1000;
    return total * count + bias;
}}
"""

OTHER = """\
int scale(int value, int factor)
{
    return value * factor;
}
"""


@unittest.skipUnless(LIZARD, "lizard not found: set NEO3X_LIZARD (in test.local.mk)")
class Detector(unittest.TestCase):
    def check(self, *sources):
        with tempfile.TemporaryDirectory() as folder:
            for n, source in enumerate(sources):
                pathlib.Path(folder, f"f{n}.cpp").write_text(source)
            return check_duplicates.find_duplicates([folder])

    def test_finds_a_copy_in_another_file(self):
        blocks = self.check(FUNCTION.format(name="clamp_sum", values="v"),
                            FUNCTION.format(name="clamp_sum", values="v"))
        self.assertEqual(len(blocks), 1)
        self.assertEqual(sorted(pathlib.Path(f).name for f, _, _ in blocks[0]), ["f0.cpp", "f1.cpp"])

    def test_finds_a_copy_with_other_names(self):
        blocks = self.check(FUNCTION.format(name="clamp_sum", values="v"),
                            FUNCTION.format(name="bounded_total", values="data"))
        self.assertEqual(len(blocks), 1)

    def test_different_code_passes(self):
        self.assertEqual(self.check(FUNCTION.format(name="clamp_sum", values="v"), OTHER), [])


@unittest.skipUnless(LIZARD, "lizard not found: set NEO3X_LIZARD (in test.local.mk)")
class Repository(unittest.TestCase):
    def test_no_copied_code(self):
        blocks = check_duplicates.find_duplicates([str(check_duplicates.ROOT / p) for p in check_duplicates.DEFAULT_PATHS])
        self.assertEqual(blocks, [], "copied code; run tools/check_duplicates.py and reuse one copy")


if __name__ == "__main__":
    unittest.main()
