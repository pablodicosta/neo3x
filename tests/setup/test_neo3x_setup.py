# SPDX-License-Identifier: GPL-2.0-or-later
import io
import pathlib
import shutil
import tempfile
import unittest
import zipfile

import freedos
import neo3x_setup
import shh

# Screens of Setup as tesseract read them in a real run, misreadings included.
SYSTEM_FILES = """Windows Se!
Setup
Setup cannot find or cannot update your system
files on drive A If you started your system from
afloppy disk, be sure to remove wr
To copy system files tb your Windows directory,
choose Cancel.
Retry | |cancel"""
SAVED = """Windows Setup
The updated version of your CONFIG.SYS file
has been saved as CAWINDOWSICONFIG.WIN."""
PROGRESS = """Windows Setup
Microsoft Windows" in the Getting Started book.
- If you've used Windows before, see "New
the Getting Started book."""


class Dialogs(unittest.TestCase):
    def test_answers(self):
        self.assertEqual(neo3x_setup.answer_for(SYSTEM_FILES)[0], "esc")
        self.assertEqual(neo3x_setup.answer_for(SAVED)[0], "ret")
        self.assertIsNone(neo3x_setup.answer_for(PROGRESS))

    def test_failures(self):
        for screen in (SYSTEM_FILES, SAVED, PROGRESS, "C:\\W31SETUP>SETUP /H:C:\\W31SETUP\\NEO3X.SHH"):
            self.assertIsNone(neo3x_setup.FAILURES.search(screen), screen)
        for screen in ("Not enough disk space", "General Protection Fault", "Bad command or file name"):
            self.assertIsNotNone(neo3x_setup.FAILURES.search(screen), screen)


class Machine(unittest.TestCase):
    def setUp(self):
        self.tmp = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp)

    def test_refuses_a_folder_in_use(self):
        (self.tmp / "m").mkdir()
        (self.tmp / "m" / "other.txt").write_text("x")
        with self.assertRaisesRegex(neo3x_setup.SetupError, "not empty"):
            neo3x_setup.install(["nothing"], self.tmp / "m", quiet=True)

    def test_required_files(self):
        windows = self.tmp / "WINDOWS"
        for name in neo3x_setup.REQUIRED[1:]:
            (windows / name).parent.mkdir(parents=True, exist_ok=True)
            (windows / name).write_bytes(b"")
        self.assertEqual(neo3x_setup.missing_files(windows), ["WIN.COM"])


class AnswerFile(unittest.TestCase):
    def test_contents(self):
        text = shh.setup_shh("Ada Lovelace")
        self.assertTrue(text.endswith("\r\n") and "\n" not in text.replace("\r\n", ""))
        lines = text.split("\r\n")
        for line in ("showsysinfo=no", "display = vga", "mouse = ps2mouse", "network = nonet", "C:\\WINDOWS",
                     '"Ada Lovelace"', "configfiles = save", "endopt = exit"):
            self.assertIn(line, lines)
        self.assertNotIn("[options]", lines, "no tutorial and no application search")

    def test_files_of_dos(self):
        """What a PC has on C: for setup programs; those that are there already stay."""
        with tempfile.TemporaryDirectory() as folder:
            drive_c = pathlib.Path(folder)
            (drive_c / "CONFIG.SYS").write_bytes(b"own")
            neo3x_setup.make_dos_files(drive_c)
            self.assertEqual((drive_c / "CONFIG.SYS").read_bytes(), b"own")
            self.assertIn(b"PATH C:\\WINDOWS;C:\\DOS\r\n", (drive_c / "AUTOEXEC.BAT").read_bytes())
            share = (drive_c / "DOS/SHARE.EXE").read_bytes()
            self.assertEqual(share[:2], b"MZ")
            self.assertEqual((int.from_bytes(share[4:6], "little") - 1) * 512 + int.from_bytes(share[2:4], "little"), len(share))

    def test_user_names(self):
        for bad in ("", 'say "hi"', "x" * 31, "naïve"):
            with self.assertRaises(ValueError):
                shh.setup_shh(bad)


@unittest.skipUnless(shutil.which("nasm"), "needs nasm")
class BootSector(unittest.TestCase):
    def test_assembled_from_the_kernel_sources_and_cached(self):
        tmp = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, tmp)
        sources = io.BytesIO()
        with zipfile.ZipFile(sources, "w") as zipped:
            zipped.writestr("boot/boot.asm", "%ifndef ISFAT12\n%error FAT12 only\n%endif\n"
                                             "times 510 db 0x90\ndw 0xAA55\n")
        kernel = tmp / "kernel.zip"
        with zipfile.ZipFile(kernel, "w") as zipped:
            zipped.writestr("SOURCE/KERNEL/SOURCES.ZIP", sources.getvalue())
        sector = freedos.boot_sector(kernel, cache=tmp / "cache")
        self.assertEqual(sector, b"\x90" * 510 + b"\x55\xaa")
        (tmp / "cache").joinpath(next((tmp / "cache").iterdir()).name).write_bytes(b"cached")
        self.assertEqual(freedos.boot_sector(kernel, cache=tmp / "cache"), b"cached")


if __name__ == "__main__":
    unittest.main()
