# SPDX-License-Identifier: GPL-2.0-or-later
"""The installer, live: installs Windows 3.1 from the user's disks
(NEO3X_WIN31_MEDIA, set in test.local.mk), imports the result as an
installed folder, and starts the reference VM of the machine with
tools/refvm.py. Run by `make test-vm`; about two minutes."""
import hashlib
import json
import os
import pathlib
import shutil
import subprocess
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "setup"))

import neo3x_setup  # noqa: E402

OUT = ROOT / "build" / "vmtest-setup"
MEDIA = os.environ.get("NEO3X_WIN31_MEDIA", "")
TOOLS = ("qemu-system-i386", "qemu-img", "tesseract", "mformat", "mcopy", "nasm")


def digests(folder):
    return {p.relative_to(folder): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in sorted(pathlib.Path(folder).rglob("*")) if p.is_file()}


def refvm(*args):
    done = subprocess.run([sys.executable, "-I", str(ROOT / "tools" / "refvm.py"), "--run", str(OUT / "refvm"), *args],
                          capture_output=True, text=True, timeout=300)
    if done.returncode:
        raise AssertionError(f"refvm {' '.join(args)} failed:\n{done.stdout}{done.stderr}")
    return done.stdout


@unittest.skipUnless(all(shutil.which(t) for t in TOOLS), "needs " + ", ".join(TOOLS))
@unittest.skipUnless(MEDIA and pathlib.Path(MEDIA).is_dir(),
                     "set NEO3X_WIN31_MEDIA to a folder with the Windows 3.1 disks (in test.local.mk)")
class InstallFromDisks(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        shutil.rmtree(OUT, ignore_errors=True)
        OUT.mkdir(parents=True)
        cls.media_before = digests(MEDIA)
        cls.machine = OUT / "machine"
        neo3x_setup.install([MEDIA], cls.machine, quiet=True)

    def test_windows_installed_in_drive_c(self):
        windows = self.machine / "drive_c" / "WINDOWS"
        self.assertEqual(neo3x_setup.missing_files(windows), [])
        self.assertGreater(len(list(windows.rglob("*"))), 200)
        for group in ("MAIN.GRP", "ACCESSOR.GRP", "GAMES.GRP", "STARTUP.GRP"):
            self.assertTrue((windows / group).is_file(), group)
        system_ini = (windows / "SYSTEM.INI").read_text(encoding="cp437")
        self.assertIn("display.drv=vga.drv", system_ini)
        self.assertIn("shell=progman.exe", system_ini)

    def test_machine_description_and_log(self):
        description = json.loads((self.machine / "machine.json").read_text())
        self.assertEqual(description["windows"], "3.1.040")
        self.assertIn("floppy images", description["media"])
        for name in ("disk.img", "boot.img"):
            self.assertTrue((self.machine / "reference" / name).is_file(), name)
        log = (self.machine / "setup.log").read_text()
        for line in ("Setup, DOS part", "Setup, Windows part", "Setup finished", "Program Manager is on the screen"):
            self.assertIn(line, log)
        self.assertFalse((self.machine / ".setup-work").exists(), "the work folder is removed")

    def test_media_unchanged(self):
        self.assertEqual(digests(MEDIA), self.media_before)

    def test_reference_vm_starts_windows_and_traces_its_dos_calls(self):
        disk = self.machine / "reference" / "disk.img"
        before = hashlib.sha256(disk.read_bytes()).hexdigest()
        refvm("launch", "--machine", str(self.machine), "--fresh")
        try:
            refvm("int-trace", "start")
            self.assertIn("found", refvm("wait", "Program Manager", "--timeout", "120"))
            refvm("int-trace", "stop")
            trace = refvm("int-trace", "read", "--vectors", "21,31", "--limit", "0")
            self.assertRegex(trace, r"(?m)^INT 21 AX=")
            self.assertRegex(trace, r"(?m)^INT 31 AX=")
        finally:
            refvm("quit")
        self.assertEqual(hashlib.sha256(disk.read_bytes()).hexdigest(), before, "the reference disk is never written")

    def test_import_of_the_installed_folder(self):
        source = self.machine / "drive_c" / "WINDOWS"
        imported = OUT / "imported"
        neo3x_setup.install([source], imported, quiet=True)
        self.assertEqual(digests(imported / "drive_c" / "WINDOWS"), digests(source))
        description = json.loads((imported / "machine.json").read_text())
        self.assertIn("installed Windows folder", description["media"])
        self.assertIn("Program Manager is on the screen", (imported / "setup.log").read_text())


if __name__ == "__main__":
    unittest.main()
