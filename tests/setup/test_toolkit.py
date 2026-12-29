# SPDX-License-Identifier: GPL-2.0-or-later
import hashlib
import io
import pathlib
import shutil
import tempfile
import unittest
import zipfile

import toolkit


class Fetch(unittest.TestCase):
    def setUp(self):
        self.tmp = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp)
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, "w") as zipped:
            zipped.writestr("BIN/Kernel.SYS", b"kernel")
        self.source = self.tmp / "pkg.zip"
        self.source.write_bytes(buffer.getvalue())
        self.entries = {"pkg": {"version": "1", "url": self.source.as_uri(),
                                "sha256": hashlib.sha256(buffer.getvalue()).hexdigest()}}
        self.cache = self.tmp / "cache"

    def test_downloads_once_then_uses_the_cache(self):
        logged = []
        path = toolkit.fetch("pkg", entries=self.entries, cache=self.cache, log=logged.append)
        self.source.unlink()
        self.assertEqual(toolkit.fetch("pkg", entries=self.entries, cache=self.cache, log=logged.append), path)
        self.assertEqual(len(logged), 1)
        self.assertEqual(toolkit.read_member(path, "bin/KERNEL.sys"), b"kernel")
        with self.assertRaises(toolkit.ToolkitError):
            toolkit.read_member(path, "BIN/OTHER.SYS")

    def test_refuses_a_file_with_another_checksum(self):
        self.entries["pkg"]["sha256"] = "0" * 64
        with self.assertRaisesRegex(toolkit.ToolkitError, "SHA-256 differs"):
            toolkit.fetch("pkg", entries=self.entries, cache=self.cache, log=lambda _: None)
        self.assertEqual(list(self.cache.iterdir()), [], "nothing is kept")

    def test_another_source_with_the_same_file(self):
        mirror = self.tmp / "mirror"
        mirror.mkdir()
        self.source.rename(mirror / "PKG.ZIP")
        path = toolkit.fetch("pkg", entries=self.entries, cache=self.cache, source=str(mirror), log=lambda _: None)
        self.assertEqual(toolkit.read_member(path, "BIN/KERNEL.SYS"), b"kernel")
        self.assertEqual(toolkit.location(self.entries["pkg"], "https://mirror.example/freedos/"),
                         "https://mirror.example/freedos/pkg.zip")
        self.assertEqual(toolkit.location(self.entries["pkg"]), self.entries["pkg"]["url"])
        with self.assertRaisesRegex(toolkit.ToolkitError, "has no pkg.zip"):
            toolkit.location(self.entries["pkg"], str(self.tmp / "empty"))

    def test_another_source_with_another_file_is_refused(self):
        mirror = self.tmp / "mirror"
        mirror.mkdir()
        (mirror / "pkg.zip").write_bytes(b"not the pinned file")
        with self.assertRaisesRegex(toolkit.ToolkitError, "differs from the pinned one"):
            toolkit.fetch("pkg", entries=self.entries, cache=self.cache, source=mirror.as_uri(), log=lambda _: None)

    def test_pinned_entries_are_complete(self):
        for name, entry in toolkit.ENTRIES.items():
            self.assertTrue(entry["url"].startswith("https://"), name)
            self.assertRegex(entry["sha256"], r"^[0-9a-f]{64}$", name)
            self.assertTrue(entry["license"] and entry["use"] and entry["version"], name)


if __name__ == "__main__":
    unittest.main()
