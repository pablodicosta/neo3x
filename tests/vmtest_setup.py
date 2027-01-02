# SPDX-License-Identifier: GPL-2.0-or-later
"""The installer, live: installs Windows 3.1 from the user's disks
(NEO3X_WIN31_MEDIA, set in test.local.mk), imports the result as an
installed folder, and starts the reference VM of the machine with
tools/refvm.py, under tools/w31probe.py, and with the test programs of
tests/kernel as its shell. Run by `make test-vm`; about five minutes."""
import concurrent.futures
import contextlib
import filecmp
import hashlib
import io
import itertools
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import time
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "setup"), str(ROOT / "tools"), str(ROOT / "tests/kernel")]

import dosfloppy  # noqa: E402
import neo3x_setup  # noqa: E402
import pictures  # noqa: E402
import programs  # noqa: E402
import sounds  # noqa: E402
import w31probe  # noqa: E402
import w31run  # noqa: E402
import w31s3  # noqa: E402
import webserver  # noqa: E402

OUT = ROOT / "build/tmp/vmtest-setup"
MEDIA = os.environ.get("NEO3X_WIN31_MEDIA", "")
WITH_256_COLORS = ("--colors", "256")
DOS_FLOPPY = os.environ.get("NEO3X_DOS_FLOPPY", "")
S3_DRIVERS = os.environ.get("NEO3X_S3_DRIVERS", "")
NO_PLUGIN = "build/w31probe.so is not built: needs glib-2.0 and qemu-plugin.h"
TOOLS = ("qemu-system-i386", "qemu-img", "tesseract", "mformat", "mcopy", "nasm")
DOS_DISKS = os.environ.get("NEO3X_DOS_DISKS", "")
DOS_622 = OUT / "dos622.img"
ENHANCED = {"enhanced": True, "dos": DOS_622}  # for w31run.run: the original in 386 Enhanced mode, which needs MS-DOS 6.22
NO_DOS_DISKS = "set NEO3X_DOS_DISKS to a folder with the setup disks of MS-DOS 6.22 (in test.local.mk)"
NO_DOS = "set NEO3X_DOS_FLOPPY to a boot disk of Windows 98 (in test.local.mk)"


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
    probed = ""
    drawn = None

    @classmethod
    def setUpClass(cls):
        shutil.rmtree(OUT, ignore_errors=True)
        OUT.mkdir(parents=True)
        cls.media_before = digests(MEDIA)
        cls.machine = OUT / "machine"
        neo3x_setup.install([MEDIA], cls.machine, quiet=True)
        (OUT / "sound-drivers").mkdir()
        cls.sound = w31run.sound_drivers(MEDIA, OUT / "sound-drivers")
        if DOS_DISKS:
            dosfloppy.boot_floppy(DOS_DISKS, DOS_622)

    def test_windows_installed_in_drive_c(self):
        windows = self.machine / "drive_c" / "WINDOWS"
        self.assertEqual(neo3x_setup.missing_files(windows), [])
        self.assertGreater(len(list(windows.rglob("*"))), 200)
        for group in ("MAIN.GRP", "ACCESSOR.GRP", "GAMES.GRP", "STARTUP.GRP"):
            self.assertTrue((windows / group).is_file(), group)
        self.assertEqual((windows / "SYSTEM/MCICDA.DRV").read_bytes()[:2], b"MZ", "the driver for audio CDs, from the disks")
        for name in ("AUTOEXEC.BAT", "CONFIG.SYS", "DOS/SHARE.EXE"):
            self.assertTrue((windows.parent / name).is_file(), f"{name}, which setup programs want to change")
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

    @classmethod
    def probe(cls):
        """What tools/w31probe.py finds out about a short session, measured once."""
        if cls.probed:
            return cls.probed
        scenario = OUT / "scenario.txt"
        scenario.write_text("keys alt-f r\nsleep 1\ntype notepad\nkeys ret\nstarted NOTEPAD\nsleep 1\n"
                            "keys alt-f4\nended NOTEPAD\n")
        shown = io.StringIO()
        with contextlib.redirect_stdout(shown):
            w31probe.main(["run", "--machine", str(cls.machine), "--out", str(OUT / "w31probe"),
                           "--scenario", str(scenario)])
        cls.probed = shown.getvalue()
        return cls.probed

    @unittest.skipUnless(w31probe.PLUGIN.is_file(), NO_PLUGIN)
    def test_what_the_original_modules_use_of_kernel(self):
        """The findings of docs/KERNEL.md that the design rests on, measured again."""
        report = self.probe()
        starts = report[report.index("Starts of modules"):report.index("Calls of KERNEL into")]
        order = [line.split()[0] for line in starts.splitlines()[1:]]
        self.assertEqual(order[:9], ["SYSTEM", "KEYBOARD", "MOUSE", "DISPLAY", "SOUND", "COMM", "GDI", "USER", "SHELL"])
        self.assertRegex(report, r"SignalProc .* 0020 ")
        used = report[report.index("What they read and write"):]
        self.assertRegex(used, r"a local handle's entry: GDI writes 3,")
        for block in ("task database", "module table"):
            self.assertNotIn(f"  {block}: ", used, "only TOOLHELP, which this session does not load, uses these")

    @unittest.skipUnless(w31probe.PLUGIN.is_file(), NO_PLUGIN)
    def test_gdi_and_user_start_on_neo3x_as_on_the_original(self):
        """They call the same functions of KERNEL from the same places as on
        KRNL386, until USER converts the first icon to the colours of the screen.
        The original is in Standard mode, the only one that w31probe.py can look into. In Enhanced mode
        they also see to it that some memory is not swapped out."""
        machine = self.copy("neo3x")
        for options in ((), ("--move-memory",)):
            with self.subTest(options=options):
                done = subprocess.run([str(programs.NEO3X), "--machine", str(machine), "--headless", "--size", "640x480",
                                       "--trace", "--input-script", "-", *options], input="idle\nquit\n",
                                      capture_output=True, text=True, timeout=60)
                self.assertEqual(done.returncode, 0, done.stderr[-2000:])
                calls = re.findall(r"(?m)^(GDI|USER)\.EXE, segment (\d+) at ([0-9A-F]{4})h: KERNEL\.([A-Z]\w+)", done.stderr)
                calls = [call for call in calls if call[3] != "ResourceHandlerDefault"]  # through its address: not logged there
                self.assertEqual(calls.pop(182), ("USER", "3", "002D", "GLOBALPAGELOCK"))
                self.assertEqual(calls[:1650], self.calls_on_the_original()[:1650])

    def copy(self, name, shell=None):
        """Another machine for neo3x with the same Windows"""
        machine = OUT / name
        shutil.rmtree(machine, ignore_errors=True)
        shutil.copytree(self.machine / "drive_c", machine / "drive_c")
        if shell:
            (machine / "drive_c/WINDOWS/SYSTEM.INI").write_text(w31run.shell_ini(self.machine, shell), encoding="cp437",
                                                               newline="\r\n")
        return machine

    @unittest.skipUnless(os.access("/dev/kvm", os.R_OK | os.W_OK), "needs KVM (/dev/kvm)")
    @classmethod
    def drawn_on_the_vga(cls):
        """(the folder with the programs of WITH_WINDOWS and their pictures, {program: what it wrote}) from the original, made once"""
        if not cls.drawn:
            shown = OUT / "pictures"
            shown.mkdir()
            made = {name: programs.assemble_one(shown, name) for name in programs.WITH_WINDOWS}
            with_cards = [made[name] for name in made if name in programs.WITH_SOUND_CARDS]
            without = [made[name] for name in made if name not in programs.WITH_SOUND_CARDS]
            with concurrent.futures.ThreadPoolExecutor() as pool:
                runs = [pool.submit(w31run.run, cls.machine, some, pictures=shown, sound=cards, **ENHANCED)
                        for some, cards in ((with_cards, cls.sound), (without, ()))]
            cls.drawn = shown, {name: text for run in runs for name, text in run.result().items()}
        return cls.drawn

    @unittest.skipUnless(DOS_DISKS and pathlib.Path(DOS_DISKS).is_dir(), NO_DOS_DISKS)
    def test_windows_draws_as_on_the_original(self):
        """GDI, USER, Program Manager and other programs of Windows: every pixel, in many situations."""
        shown, expected = self.drawn_on_the_vga()
        for name in programs.WITH_WINDOWS:
            program = shown / f"{name.upper()}.EXE"
            # The pictures of draws with 256 colours: test_256_colours_as_on_the_originals
            for options in ((), ("--move-memory",), *(() if name == "draws" else (WITH_256_COLORS,))):
                machine = self.copy(name, shell=program.name)
                shutil.copy(program, machine / "drive_c/WINDOWS")
                written, said = programs.run(machine, program, timeout=90,
                                             options=("--size", "640x480", *options))
                self.assertEqual(said, "exit code 0\n")
                self.assertEqual(written.splitlines(), expected[program.name].splitlines())
                for picture in programs.WITH_WINDOWS[name]:
                    with self.subTest(program=name, picture=picture, options=options):
                        self.assertEqual(pictures.difference(shown / f"{picture}.ppm", machine / f"{picture}.ppm"), "")

    @unittest.skipUnless(S3_DRIVERS and pathlib.Path(w31s3.DOSBOX_X).is_file(),
                         "needs DOSBox-X (docs/DEVTOOLS.md) and, as NEO3X_S3_DRIVERS in test.local.mk, a folder with an S3 driver")
    def test_256_colours_as_on_the_originals(self):
        """A driver of S3 answers as recorded; and every line and pixel of neo3x is as from it or from the VGA's."""
        shown = OUT / "pictures-256"
        shown.mkdir()
        made = [programs.assemble_one(shown, name) for name in (*programs.WITH_256_COLORS, *programs.WITH_WINDOWS_256)]
        s3 = w31s3.run(self.machine, made, S3_DRIVERS, pictures=shown)
        vga = self.drawn_on_the_vga()[0]
        for name in programs.WITH_256_COLORS:
            with self.subTest(program=name):
                self.assertEqual(s3[f"{name.upper()}.EXE"].splitlines(), programs.expected(name, ".256").splitlines())
        for name, (names, wrong, areas) in programs.WITH_WINDOWS_256.items():
            program = shown / f"{name.upper()}.EXE"
            machine = self.copy(f"{name}-256", shell=program.name)
            shutil.copy(program, machine / "drive_c/WINDOWS")
            written, said = programs.run(machine, program, timeout=90, options=("--size", "640x480", *WITH_256_COLORS))
            self.assertEqual(said, "exit code 0\n")
            with self.subTest(program=name):
                pairs = zip(written.splitlines(), s3[program.name].splitlines(), strict=True)
                self.assertEqual([(number, *pair) for number, pair in enumerate(pairs, 1) if pair[0] != pair[1] and number not in wrong], [])
            for picture in names:
                with self.subTest(program=name, picture=picture):
                    originals = [file for file in (shown / f"{picture}.ppm", vga / f"{picture}.ppm") if file.exists()]
                    self.assertEqual(pictures.like_neither(machine / f"{picture}.ppm", *originals, but=areas)[:9], [])

    @unittest.skipUnless(os.access("/dev/kvm", os.R_OK | os.W_OK), "needs KVM (/dev/kvm)")
    @unittest.skipUnless(DOS_DISKS and pathlib.Path(DOS_DISKS).is_dir(), NO_DOS_DISKS)
    def test_a_person_can_work_as_on_the_original(self):
        """The sessions of tests/kernel with the programs of Windows: what they
        show, and the files that they save. All at once, since they mostly wait."""
        folder = OUT / "sessions"
        others = {name: [programs.assemble_one(folder / name, file, options=("-DWITH_USER",))
                         for file in programs.SESSION_FILES.get(name, ())] for name in programs.SESSIONS}
        made = {name: programs.assemble_one(folder / name, name) for name in programs.SESSIONS}

        def original(name):
            for _ in range(6):  # it sometimes falls back to DOS after a fault (docs/KERNEL.md)
                written = w31run.run(self.machine, [made[name]], others[name], pictures=folder / name,
                                     sound=self.sound if name in programs.WITH_SOUND_CARDS else (), **ENHANCED)[made[name].name]
                if written.endswith("end\n"):
                    break
            return written

        def neo3x(name, options):
            machine = self.copy(f"sessions/{name}/neo3x{''.join(options)}", shell=made[name].name)
            for file in (made[name], *others[name]):
                shutil.copy(file, machine / "drive_c/WINDOWS")
            return machine, *programs.run(machine, made[name], timeout=300, options=("--size", "640x480", *options))

        ways = ((), ("--move-memory",), WITH_256_COLORS)
        with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
            expected = {name: pool.submit(original, name) for name in made}
            ours = {(name, options): pool.submit(neo3x, name, options) for name in made for options in ways}
        for (name, options), result in ours.items():
            machine, written, said = result.result()
            lines = expected[name].result().splitlines()
            if options == WITH_256_COLORS:
                for number, line in programs.SESSION_LINES_256.get(name, {}).items():
                    lines[number - 1] = line
            with self.subTest(session=name, options=options):
                self.assertEqual(written.splitlines(), lines)
                if name == "trouble":
                    self.assertRegex(said, r"FAULTY goes on after its mistake in FAULTY\.EXE, segment 1 at [0-9A-F]{4}h")
                elif name == "watson":
                    self.assertRegex(said, r"neo3x: FAULTY was ended: .*\n +in FAULTY\.EXE, segment 1 at [0-9A-F]{4}h")
                else:
                    self.assertEqual(said, "exit code 0\n")
            for picture, areas in programs.SESSIONS[name].items():
                with self.subTest(session=name, picture=picture, options=options):
                    self.assertEqual(pictures.difference(folder / name / f"{picture}.ppm", machine / f"{picture}.ppm",
                                                         inverted=True, but=areas), "")
            if name == "panel":
                with self.subTest("the drivers that both have", options=options):
                    self.assertTrue(pictures.part(machine / "printers.ppm", programs.SAME_DRIVERS) ==
                                    pictures.part(folder / name / "printers.ppm", programs.SAME_ON_ORIGINAL), machine / "printers.ppm")

    @unittest.skipUnless(os.access("/dev/kvm", os.R_OK | os.W_OK), "needs KVM (/dev/kvm)")
    def test_sound_as_on_the_original(self):
        """MMSYSTEM with neo3x's drivers, and with those of a Sound Blaster and an Ad Lib card. The original is in Standard
        mode: in the other one it gives the same, but for a sound that has not ended yet when waves looks."""
        folder = OUT / "sound"
        made = {name: programs.assemble_one(folder, name) for name in (*programs.WITH_SOUND, *programs.WITHOUT_ORIGINAL)}
        library = programs.assemble_one(folder, programs.SOUND_LIBRARY, "DLL")
        with_original = [made[name] for name in programs.WITH_SOUND]
        with concurrent.futures.ThreadPoolExecutor() as pool:
            original = pool.submit(w31run.run, self.machine, with_original, [library], sound=self.sound)

            def neo3x(name, *options):
                machine = self.copy(f"sound/{name}{''.join(options)}", shell=made[name].name)
                for file in (made[name], library):
                    shutil.copy(file, machine / "drive_c/WINDOWS")
                return programs.run(machine, made[name], timeout=90, options=("--size", "640x480", *options))

            ways = [(name, *options) for name in made for options in ((), ("--move-memory",))]
            ours = {way: pool.submit(neo3x, *way) for way in ways}
            heard = folder / "heard.wav"
            played = pool.submit(neo3x, "waves", "--sound", str(heard))
            recorded = pool.submit(neo3x, "records", "--microphone", str(self.machine / "drive_c/WINDOWS/TADA.WAV"))
        for (name, *options), result in ours.items():
            with self.subTest(program=name, options=options):
                written, said = result.result()
                self.assertEqual(said, "exit code 0\n")
                answers = programs.expected(name) if name in programs.WITHOUT_ORIGINAL else original.result()[made[name].name]
                self.assertEqual(written.splitlines(), answers.splitlines())
        with self.subTest("a sound from a file reaches the host as it is"):
            self.assertEqual(played.result()[1], "exit code 0\n")
            rate, sound = sounds.read(self.machine / "drive_c/WINDOWS/DING.WAV")
            self.assertIsNotNone(sounds.place_in(sounds.read(heard)[1], sound, rate))
        with self.subTest("a microphone fills the buffers"):  # QEMU's cards have none
            self.assertEqual(recorded.result()[0].splitlines(), programs.expected("records").splitlines())

    @unittest.skipUnless(os.access("/dev/kvm", os.R_OK | os.W_OK), "needs KVM (/dev/kvm)")
    @unittest.skipUnless(DOS_FLOPPY and pathlib.Path(DOS_FLOPPY).is_file(), NO_DOS)
    def test_drives_as_on_the_original(self):
        """Floppies that are changed, a CD-ROM drive, the boxes for an empty drive, and File Manager with both."""
        folder = OUT / "drives"
        images = programs.make_disks(folder / "images")
        before = digests(images)
        cd = images / f"{programs.CD}.iso"
        writing = (*programs.WRITES_TO_DISKS, "diskwork")
        made = {name: programs.assemble_one(folder, name) for name in (*programs.WITH_DISKS, *writing, *programs.DISK_SESSIONS)}

        def original(name):  # each with a PC of its own: they take out the CD
            kind = ENHANCED if name in writing else {"dos": DOS_FLOPPY, "cd": cd}
            return w31run.run(self.machine, [made[name]], pictures=folder, disks=images, timeout=150, **kind)[made[name].name].splitlines()

        def neo3x(name, *options):
            machine = self.copy(f"drives/{name}{''.join(options)}", shell=made[name].name)
            shutil.copy(made[name], machine / "drive_c/WINDOWS")
            own = programs.make_disks(machine / "images") if name in writing else images
            return machine, *programs.run(machine, made[name], timeout=150, images=own, options=(
                "--size", "640x480", *(() if name in writing else ("--cd", str(cd))), *options))

        ways = [(name, *options) for name in programs.DISK_SESSIONS for options in ((), ("--move-memory",))]
        with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
            originals = {name: pool.submit(original, name) for name in made}
            ours = {way: pool.submit(neo3x, *way) for way in ways}
        for name in (*programs.WITH_DISKS, *programs.WRITES_TO_DISKS):
            with self.subTest(program=name):
                self.assertEqual(originals[name].result(), programs.expected(name).splitlines())
        for way in ways:
            if way[0] in writing:
                with self.subTest("File Manager's copy of a disk", options=way[1:]):
                    copied = ours[way].result()[0] / "images"
                    self.assertTrue(filecmp.cmp(copied / "work.img", copied / "first.img", shallow=False))
        for (name, *options), result in ours.items():
            machine, written, said = result.result()
            with self.subTest(session=name, options=options):
                self.assertEqual(written.splitlines(), originals[name].result(), said)
            for picture in programs.DISK_SESSIONS[name]:
                with self.subTest(session=name, picture=picture, options=options):
                    self.assertEqual(pictures.difference(folder / f"{picture}.ppm", machine / f"{picture}.ppm", inverted=True), "")
        self.assertEqual(digests(images), before, "a CD and a protected disk are never written, and these programs write to no other")

    @unittest.skipUnless(os.access("/dev/kvm", os.R_OK | os.W_OK), "needs KVM (/dev/kvm)")
    def test_windows_starts_again_as_on_the_original(self):
        folder = OUT / "restarts"
        program, of_dos = programs.assemble_one(folder, "restarts"), programs.assemble_one(folder, "nothing", "COM")
        expected = w31run.run(self.machine, [program], [of_dos])[program.name]
        machine = self.copy("restarts/neo3x", shell=program.name)
        shutil.copy(program, machine / "drive_c/WINDOWS")
        written, said = programs.run(machine, program, timeout=60, options=("--size", "640x480"))
        self.assertEqual(written.splitlines(), expected.splitlines())
        self.assertEqual(said, "exit code 0\nneo3x: before Windows starts again, a program of DOS should run, which neo3x cannot do yet: "
                               "C:\\WINDOWS\\NOTHING.COM one two\n")

    def test_a_cd_with_music(self):
        """MCI plays its tracks with the original's driver, which the installer took from Windows' disks."""
        images = programs.make_disks(OUT / "music")
        machine = self.copy("music/neo3x")
        program = programs.assemble_one(machine / "drive_c", "albums", of="WINDOWS")
        heard = machine / "heard.wav"
        written, said = programs.run(machine, program, timeout=60, options=(
            "--size", "640x480", "--cd", str(images / f"{programs.MUSIC_CD}.cue"), "--sound", str(heard)))
        self.assertEqual((written.splitlines(), said), (programs.expected("albums").splitlines(), "exit code 0\n"))
        samples = sounds.read(heard)[1]
        # Of each track the left side has its number times 1000 (disks.py).
        pieces = [(left // 1000, sum(1 for _ in same) / 44100) for left, same in itertools.groupby(samples)]
        played = [(track, round(seconds, 1)) for track, seconds in pieces if track and seconds > 0.2]
        self.assertEqual([track for track, _ in played], [2, 4, 3, 2])
        self.assertEqual(played[1], (4, 3.0), "the last track to its end")
        for (_, seconds), wanted in zip(played[::2], (1.6, 1.1), strict=True):  # 30 and 20 ticks
            self.assertAlmostEqual(seconds, wanted, delta=0.3)

    def test_errors_of_the_coprocessor(self):
        """WIN87EM.DLL gets them at interrupt 75h: turned off, they stay without effect, and more numbers than the
        coprocessor has room for are not lost."""
        folder = OUT / "coprocessor"
        made = {name: programs.assemble_one(folder, name) for name in programs.WITH_COPROCESSOR}
        original = w31run.run(self.machine, list(made.values()), accel="tcg", timeout=120)
        for name, emulated in programs.WITH_COPROCESSOR.items():
            expected = programs.expected(name).splitlines()
            with self.subTest(program=name, on="the original"):
                self.assertEqual(original[made[name].name].splitlines(), [emulated.get(i, line) for i, line in enumerate(expected, 1)])
            for options in ((), ("--move-memory",)):
                with self.subTest(program=name, options=options):
                    machine = self.copy(f"coprocessor/{name}{''.join(options)}", shell=made[name].name)
                    shutil.copy(made[name], machine / "drive_c/WINDOWS")
                    written, said = programs.run(machine, made[name], options=("--size", "640x480", *options))
                    self.assertEqual((written.splitlines(), said), (expected, "exit code 0\n"))

    def test_a_file_from_a_web_server(self):
        """WINSOCK.DLL with the original USER: its messages, and its blocking hook."""
        page = bytes(range(251)) * 400
        for options in ((), ("--move-memory",)):
            with self.subTest(options=options), webserver.serve({"/page": page}, pause=0.03) as port:
                machine = self.copy(f"network/neo3x{''.join(options)}")
                program, expected = programs.assemble_fetch(
                    lambda *given, to=machine: programs.assemble_one(to / "drive_c", "fetch", of="WINDOWS", options=given), port, page, "-DWITH_USER")
                written, said = programs.run(machine, program, options=("--size", "640x480", "--network", *options))
                self.assertEqual([line for line in written.splitlines() if "received" in line or "sum" in line], expected, written)
                self.assertEqual(said, "exit code 0\n")

    def test_a_person_records_and_plays(self):
        """Sound Recorder saves what the microphone hears, and Media Player plays music, for as long as nobody stops it."""
        machine = self.copy("recorder")
        source, heard = machine / "drive_c/WINDOWS/TADA.WAV", machine / "heard.wav"
        steps = (("@press alt-f r", 1), ("@type SOUNDREC.EXE", 0.5), ("@press enter", 3), ("@press tab tab", 0.5), ("@press space", 3), ("@press space", 1.5),
                 ("@press alt-f a", 1), ("@type C:\\HEARD.WAV", 0.5), ("@press enter", 2), ("@press alt-f4", 1),
                 ("@press alt-f r", 1), ("@type mplayer canyon.mid", 0.5), ("@press enter", 3), ("@press space", 6),
                 ("@press alt-f4", 2), ("@press alt-f x", 1), ("@press enter", 0))
        with subprocess.Popen([str(programs.NEO3X), "--machine", str(machine), "--headless", "--size", "640x480", "--input-script", "-",
                               "--microphone", str(source), "--sound", str(heard)], stdin=subprocess.PIPE, stderr=subprocess.PIPE, text=True) as neo3x:
            time.sleep(4)
            for wish, seconds in steps:
                neo3x.stdin.writelines(programs.answer(wish, machine))
                neo3x.stdin.flush()
                time.sleep(seconds)
            said = neo3x.communicate(timeout=30)[1]
        self.assertEqual((neo3x.returncode, said), (0, ""))
        (rate, sound), (saved_rate, saved) = sounds.read(source), sounds.read(machine / "drive_c/HEARD.WAV")
        self.assertEqual((saved_rate, saved[:len(sound)]), (rate, sound))
        self.assertEqual(set(saved[len(sound):]), {0}, "behind it nothing was to be heard")
        music = [loud for loud in sounds.loudest(sounds.read(heard)[1], 60) if loud]
        self.assertGreater(len(music), 6, f"the loudest sample of each second that is not silent: {music}")

    def at_the_desktop(self, machine, *wishes):
        """Program Manager gets the input, each part when Windows has nothing to do; then Exit Windows."""
        lines = [line for wish in [*wishes, "@press alt-f x", "@press enter"]
                 for line in ["idle\n", *programs.answer(wish, machine)]]
        done = subprocess.run([str(programs.NEO3X), "--machine", str(machine), "--headless", "--size", "640x480",
                               "--input-script", "-"], input="".join(lines), capture_output=True, text=True, timeout=60)
        self.assertEqual(done.returncode, 0)
        return done.stderr

    def test_neo3x_rests_while_an_error_box_is_open(self):
        """USER asks for input without end then; otherwise "idle" would never come."""
        machine = self.copy("box")
        programs.assemble_one(machine / "drive_c/WINDOWS", "faulty", options=("-DWITH_USER",))
        said = self.at_the_desktop(machine, "@press alt-f r", "@type FAULTY.EXE p", "@press enter", "@press enter", "@press enter")
        self.assertRegex(said, r"FAULTY was ended because of its mistake in FAULTY\.EXE, segment 1 at [0-9A-F]{4}h")

    def test_exit_windows_keeps_what_was_changed(self):
        """A new group in Program Manager, Exit Windows, and the next start: it looks the same."""
        machine = self.copy("exit")
        new_group = ("@press alt-f n alt-g enter", "@type Mine", "@press enter")
        settings, written = machine / "drive_c/WINDOWS/PROGMAN.INI", []
        for start, wishes in enumerate((new_group, ())):
            self.assertEqual(self.at_the_desktop(machine, *wishes, f"@picture {start}"), "")
            written.append(settings.stat().st_mtime_ns)
        self.assertIn("MINE.GRP", settings.read_text(encoding="cp437"))
        self.assertEqual(*written, "Program Manager sets the same values again: no reason to wait for the disk")
        self.assertEqual(pictures.difference(machine / "0.ppm", machine / "1.ppm"), "")

    def test_a_start_and_exit_windows_change_no_file(self):
        """Neither neo3x nor Windows writes anything when the user changes nothing."""
        machine = self.copy("unchanged")
        self.at_the_desktop(machine)  # the first time, Program Manager saves its place for this screen
        before = digests(machine / "drive_c")
        self.assertEqual(self.at_the_desktop(machine), "")
        self.assertEqual(digests(machine / "drive_c"), before)

    def test_arguments_that_user_and_gdi_refuse_are_named(self):
        machine = self.copy("refused")
        programs.assemble_one(machine / "drive_c/WINDOWS", "refused")
        done = subprocess.run([str(programs.NEO3X), "--machine", str(machine), "--headless", "--program",
                               "C:\\WINDOWS\\REFUSED.EXE"], capture_output=True, text=True, timeout=60)
        self.assertEqual(done.returncode, 0)
        self.assertEqual(re.findall(r"(?m)^neo3x: REFUSED called (\S+) with a bad (.*); the function did nothing\n"
                                    r" +in REFUSED\.EXE, segment 1 at [0-9A-F]{4}h$", done.stderr), [
            ("USER.SENDMESSAGE", "window handle, 1234h"), ("USER.SHOWWINDOW", "window handle, 4321h"),
            ("USER.REGISTERCLASS", "pointer, 0000:0000"), ("GDI.SELECTOBJECT", "device context, 1111h"),
            ("GDI.DELETEOBJECT", "GDI object, 2223h"), ("USER.GETWINDOWTEXT", "window handle, 5555h")])

    def calls_on_the_original(self):
        """[(module, segment, place, function)] of GDI and USER, from GDI's start"""
        modules = dict(re.findall(r"(?m)^  (GDI|USER) .* segments (.*)$", self.probe()))
        owners = {int(selector, 16): (name, str(number)) for name, selectors in modules.items()
                  for number, selector in enumerate(selectors.split(), 1)}
        logged = w31probe.read_calls(OUT / "w31probe/log.txt")
        start = next(number for number, call in enumerate(logged) if call.name == "start:GDI")
        return [(*owners[call.registers["caller_cs"]], f"{call.registers['caller_ip']:04X}", call.name.split(".")[0])
                for call in logged[start:] if call.registers["caller_cs"] in owners and "." in call.name]

    @unittest.skipUnless(os.access("/dev/kvm", os.R_OK | os.W_OK), "needs KVM (/dev/kvm)")
    @unittest.skipUnless(DOS_DISKS and pathlib.Path(DOS_DISKS).is_dir(), NO_DOS_DISKS)
    def test_the_original_kernel_answers_the_test_programs_as_expected(self):
        """What neo3x is compared with (tests/kernel/test_kernel.py) is still what KRNL386 does, in Enhanced mode.
        The results in Standard mode are not measured again (decided by the user, 2027-01-01)."""
        folder = OUT / "programs"
        folder.mkdir()
        made, files = programs.assemble(folder)
        system = {program.name: programs.system_files(program) for program in made.values()}
        results = w31run.run(self.machine, made.values(), files, system=system, **ENHANCED)
        for name, program in made.items():
            with self.subTest(program=name):
                expected, found = programs.expected_enhanced(name, results[program.name])
                for number, line in programs.ON_MS_DOS.get(name, {}).items():
                    expected[number - 1] = line
                self.assertEqual(found, expected)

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
