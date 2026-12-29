# SPDX-License-Identifier: GPL-2.0-or-later
import pathlib
import shutil
import struct
import tempfile
import unittest

import fat

MTOOLS = all(shutil.which(t) for t in ("mformat", "mcopy", "mmd", "mtype", "minfo"))


@unittest.skipUnless(MTOOLS, "needs mtools")
class Volumes(unittest.TestCase):
    def setUp(self):
        self.tmp = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp)

    def test_hard_disk_partition_table(self):
        disk = self.tmp / "disk.img"
        offset = fat.create_hard_disk(disk)
        data = disk.read_bytes()
        self.assertEqual(len(data), 260 * 16 * 63 * 512)
        self.assertEqual(data[510:512], b"\x55\xaa")
        boot, start_chs, kind, end_chs, start, count = struct.unpack("<B3sB3sII", data[446:462])
        self.assertEqual((boot, kind, start, count), (0x80, 0x06, 63, 260 * 16 * 63 - 63))
        self.assertEqual(start_chs, bytes([1, 1, 0]))            # cylinder 0, head 1, sector 1
        self.assertEqual(end_chs, bytes([15, 63 | 0x40, 3]))     # cylinder 259, head 15, sector 63
        self.assertEqual(offset, 63 * 512)
        self.assertIn("FAT16", fat.mtools("minfo", "-i", fat.volume(disk, offset), "::"))

    def test_files_in_and_out(self):
        disk = self.tmp / "disk.img"
        offset = fat.create_hard_disk(disk)
        source = self.tmp / "src"
        (source / "SUB").mkdir(parents=True)
        (source / "A.TXT").write_bytes(b"alpha")
        (source / "SUB" / "B.BIN").write_bytes(bytes(range(256)))
        fat.make_dir(disk, offset, "DIR")
        fat.copy_in(disk, offset, sorted(source.iterdir()), "DIR")
        fat.write_file(disk, offset, "DIR\\C.INI", b"[x]\r\n")
        self.assertEqual(fat.read_file(disk, offset, "DIR/A.TXT"), b"alpha")
        fat.copy_out(disk, offset, "DIR", self.tmp / "out")
        out = self.tmp / "out" / "DIR"
        self.assertEqual((out / "SUB" / "B.BIN").read_bytes(), bytes(range(256)))
        self.assertEqual((out / "C.INI").read_bytes(), b"[x]\r\n")

    def test_floppy_keeps_the_boot_code(self):
        code = bytes(range(256)) * 2
        sector = code[:510] + b"\x55\xaa"
        floppy = self.tmp / "boot.img"
        fat.create_floppy(floppy, sector, {"KERNEL.SYS": b"k", "AUTOEXEC.BAT": b"@ECHO OFF\r\n"}, "TEST")
        data = floppy.read_bytes()
        self.assertEqual(len(data), fat.FLOPPY_BYTES)
        self.assertEqual(data[0x3E:0x200], sector[0x3E:], "the code after the BIOS parameter block is kept")
        self.assertTrue(fat.is_fat_floppy(floppy))
        self.assertEqual(fat.read_file(floppy, 0, "KERNEL.SYS"), b"k")
        self.assertEqual(sorted(p for p in floppy.parent.iterdir()), [floppy], "no staging files left")


if __name__ == "__main__":
    unittest.main()
