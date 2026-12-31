# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/w31s3.py without DOSBox-X (tests/vmtest_setup.py runs it live)."""
import pathlib
import tempfile
import unittest

import w31run
import w31s3

INI = "[boot]\nshell=A.EXE\n386grabber=vga.3gr\ndisplay.drv=vga.drv\n\n[386Enh]\ndisplay=*vddvga\nkeyboard=*vkd\n"
DESCRIPTION = "\n[boot.description]\ndisplay.drv=VGA\n"


class W31S3(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = pathlib.Path(folder.name)

    def test_the_three_files_of_a_driver(self):
        for name in ("S3X.DRV", "vdds3.386", "S3.3GR", "readme.txt"):
            (self.folder / name).touch()
        self.assertEqual({kind: file.name for kind, file in w31s3.driver_files(self.folder).items()},
                         {"drv": "S3X.DRV", "386": "vdds3.386", "3gr": "S3.3GR"})
        (self.folder / "S3Y.DRV").touch()
        with self.assertRaisesRegex(w31s3.S3Error, r"one \.DRV file of an S3 driver, but has 2"):
            w31s3.driver_files(self.folder)

    def test_settings_for_the_driver(self):
        driver = {"drv": pathlib.Path("S3X.DRV"), "386": pathlib.Path("VDDS3.386"), "3gr": pathlib.Path("S3.3GR")}
        self.assertEqual(w31s3.system_ini(INI + DESCRIPTION, driver),
                         "[boot]\nshell=A.EXE\n386grabber=S3.3GR\ndisplay.drv=S3X.DRV\n\n[386Enh]\ndisplay=VDDS3.386\nkeyboard=*vkd\n"
                         f"{DESCRIPTION}\n[display]\nscreen-size=640\ncolor-format=8\ndpi=96\n")
        with self.assertRaisesRegex(w31s3.S3Error, r"no line 386grabber= in its section \[boot\]"):
            w31s3.system_ini(INI.replace("386grabber", "grabber"), driver)

    def test_keys_have_the_emulators_numbers(self):
        codes = [int(code, 16) for code in w31run.steps("@press alt-f4 up")[0].split()[1:]]
        events = w31s3.key_events(codes)
        alt, f4, up = (w31s3.KEYS.index(name) + 1 for name in ("alt", "f4", "up"))
        self.assertEqual([(event["kind"], event["key_id"]) for event in events],
                         [("key_make", alt), ("key_make", f4), ("key_break", f4), ("key_break", alt), ("key_make", up), ("key_break", up)])
        self.assertEqual([event["at"] for event in events], [place * w31s3.KEY_TIME for place in range(6)])
        self.assertEqual(set(w31run.SCAN_CODES) - set(w31s3.KEYS), set(), "every key that w31run knows")

    def test_a_picture_from_the_cards_memory(self):
        size, line = w31s3.WIDTH * w31s3.HEIGHT, w31s3.WIDTH + 8  # the card's lines may be longer
        memory = bytes(4) + b"".join(bytes([y % 2]) * w31s3.WIDTH + bytes(8) for y in range(w31s3.HEIGHT))
        palette = bytes([0, 0, 0, 63, 32, 1]) + bytes(3 * 254)
        shown = {"width": 640, "height": 480, "bpp": 8, "start_address": 4, "pitch": line, "raw_hex": memory.hex(), "dac_hex": palette.hex()}
        numbers, colors = w31s3.picture_of(shown)
        self.assertEqual((len(numbers), numbers[0], numbers[w31s3.WIDTH], colors), (size, 0, 1, palette))
        picture = w31s3.ppm(numbers, colors)
        self.assertEqual(picture[:15], b"P6\n640 480\n255\n")
        self.assertEqual(picture[15:18] + picture[15 + 640 * 3:18 + 640 * 3], bytes([0, 0, 0, 255, 130, 4]))
        with self.assertRaisesRegex(w31s3.S3Error, "640x480 pixels of 4 bits"):
            w31s3.picture_of({**shown, "bpp": 4})
