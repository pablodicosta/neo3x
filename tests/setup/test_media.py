# SPDX-License-Identifier: GPL-2.0-or-later
import hashlib
import pathlib
import shutil
import struct
import tempfile
import unittest

import fat
import media

MTOOLS = all(shutil.which(t) for t in ("mformat", "mcopy", "minfo"))
BOOT = bytes(510) + b"\x55\xaa"


def setup_inf(disks=3, version="3.1.040", title="Installing Windows 3.1"):
    lines = ["[setup]", f'    title = "{title}"', "[data]", f'    Version   = "{version}"', "[disks]"]
    lines += [f'    {n} =. ,"Microsoft Windows 3.1 Disk #{n}",disk{n}' for n in range(1, disks + 1)]
    return "\r\n".join(lines) + "\r\n"


def disk_files(n, disks=3, **inf):
    files = {f"DISK{n}": b"", f"FILE{n}.EX_": bytes([n]) * 100}
    if n == 1:
        files.update({"SETUP.EXE": b"MZ", "SETUP.INF": setup_inf(disks, **inf).encode()})
    return files


def write(folder, files):
    folder.mkdir(parents=True, exist_ok=True)
    for name, data in files.items():
        (folder / name).write_bytes(data)
    return folder


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp)
        self.work = self.tmp / "work"


class Folders(Base):
    def test_one_folder_per_disk(self):
        for n in (1, 2, 3):
            write(self.tmp / "set" / f"Disk{n}", disk_files(n))
        found = media.gather([self.tmp / "set"], self.work)
        self.assertEqual((found.kind, found.version), ("disks", "3.1.040"))
        self.assertEqual(sorted(p.name for p in found.root.iterdir()),
                         ["DISK1", "DISK2", "DISK3", "FILE1.EX_", "FILE2.EX_", "FILE3.EX_", "SETUP.EXE", "SETUP.INF"])

    def test_merged_folder_with_lower_case_names(self):
        merged = {}
        for n in (1, 2, 3):
            merged.update({name.lower(): data for name, data in disk_files(n).items()})
        found = media.gather([write(self.tmp / "all", merged)], self.work)
        self.assertTrue((found.root / "SETUP.INF").exists())

    def test_names_the_missing_disk(self):
        for n in (1, 3):
            write(self.tmp / "set" / f"Disk{n}", disk_files(n))
        with self.assertRaisesRegex(media.MediaError, r"Disk #2 \(no file DISK2\)"):
            media.gather([self.tmp / "set"], self.work)

    def test_identical_files_on_two_disks_are_fine_different_ones_are_not(self):
        write(self.tmp / "set" / "Disk1", {**disk_files(1, 2), "README.TXT": b"same"})
        write(self.tmp / "set" / "Disk2", {**disk_files(2, 2), "README.TXT": b"same"})
        media.gather([self.tmp / "set"], self.work)
        (self.tmp / "set" / "Disk2" / "README.TXT").write_bytes(b"other")
        with self.assertRaisesRegex(media.MediaError, "README.TXT differs"):
            media.gather([self.tmp / "set"], self.tmp / "work2")

    def test_other_windows_versions_are_refused(self):
        for inf in ({"version": "3.11"}, {"title": "Installing Windows for Workgroups 3.1"}):
            folder = write(self.tmp / str(len(inf)) / inf.get("version", "wfw"), disk_files(1, 1, **inf))
            with self.assertRaisesRegex(media.MediaError, "supports Windows 3.1"):
                media.gather([folder], self.tmp / "w" / folder.name)

    def test_not_windows(self):
        with self.assertRaisesRegex(media.MediaError, "found no Windows 3.1"):
            media.gather([write(self.tmp / "x", {"A.TXT": b""})], self.work)


class Installed(Base):
    FILES = ("WIN.COM", "WIN.INI", "SYSTEM.INI", "PROGMAN.EXE", "SYSTEM/KRNL386.EXE", "SYSTEM/USER.EXE",
             "SYSTEM/GDI.EXE")

    def make(self, names, version=(3, 10), **contents):
        folder = self.tmp / f"windows{len(list(self.tmp.iterdir()))}"
        # As in a real file: something before it, the signature, the structure's own version, the file's
        said = b"MZ" * 50 + struct.pack("<IIHHHH", 0xfeef04bd, 0x10000, version[1], version[0], 103, 0)
        for name in names:
            path = folder / name.lower()
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(contents.get(path.stem, said))
        return folder

    def test_found_whatever_the_case(self):
        found = media.gather([self.make(self.FILES)], self.work)
        self.assertEqual(found.kind, "installed")

    def test_lists_missing_files(self):
        with self.assertRaisesRegex(media.MediaError, "SYSTEM/GDI.EXE"):
            media.gather([self.make(self.FILES[:-1])], self.work)

    def test_other_windows_versions_are_refused(self):
        files = (*self.FILES, "SYSTEM/SETUP.INF")
        for_workgroups = setup_inf(title="Installing Windows for Workgroups 3.1").encode()
        self.assertEqual(media.gather([self.make(files, setup=setup_inf().encode())], self.work).kind, "installed")
        for version, setup, reason in (((3, 11), setup_inf().encode(), "is Windows 3.11; neo3x supports Windows 3.1"),
                                       ((3, 0), setup_inf().encode(), "is Windows 3.00; neo3x"),
                                       ((3, 10), for_workgroups, "is Windows for Workgroups; neo3x")):
            with self.subTest(reason=reason), self.assertRaisesRegex(media.MediaError, reason):
                media.gather([self.make(files, version, setup=setup)], self.work)
        with self.assertRaisesRegex(media.MediaError, "SYSTEM/USER.EXE does not say its version"):
            media.gather([self.make(self.FILES, user=b"MZ")], self.work)


@unittest.skipUnless(MTOOLS, "needs mtools")
class Images(Base):
    def make_images(self, folder, count=3):
        folder.mkdir(parents=True)
        for n in range(1, count + 1):
            fat.create_floppy(folder / f"Disk{n:02}.img", BOOT, disk_files(n, count), f"DISK{n}")
        return sorted(folder.iterdir())

    def test_image_files_and_a_folder_of_images(self):
        images = self.make_images(self.tmp / "imgs")
        before = [hashlib.sha256(p.read_bytes()).hexdigest() for p in images]
        self.assertEqual(media.gather(list(reversed(images)), self.work).kind, "disks")
        found = media.gather([self.tmp / "imgs"], self.tmp / "work2")
        self.assertIn("3 floppy images", found.description)
        self.assertEqual(before, [hashlib.sha256(p.read_bytes()).hexdigest() for p in images], "media are read only")

    def test_not_a_floppy_image(self):
        bad = self.tmp / "bad.img"
        bad.write_bytes(b"\x00" * 4096)
        with self.assertRaisesRegex(media.MediaError, "not a FAT floppy"):
            media.gather([bad], self.work)


class Helpers(unittest.TestCase):
    def test_natural_order(self):
        names = ["Disk10.img", "Disk2.img", "Disk1.img"]
        self.assertEqual(sorted(names, key=media.natural_key), ["Disk1.img", "Disk2.img", "Disk10.img"])

    def test_ini_sections(self):
        sections = media.ini_sections('[A]\r\n; comment\r\nx = 1 ; note\r\n"quoted ; kept"\r\n[b]\r\ny=2\r\n')
        self.assertEqual(sections, {"a": ["x = 1", '"quoted ; kept"'], "b": ["y=2"]})


if __name__ == "__main__":
    unittest.main()
