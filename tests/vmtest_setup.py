# SPDX-License-Identifier: GPL-2.0-or-later
"""The installer, live: installs Windows 3.1 from the user's disks
(NEO3X_WIN31_MEDIA, set in test.local.mk), imports the result as an
installed folder, and starts the reference VM of the machine with
tools/refvm.py. And neo3x with this Windows, against what the original
answered and showed in the same tests (originals.py). Run by `make test-vm`."""
import concurrent.futures
import contextlib
import filecmp
import functools
import hashlib
import io
import itertools
import json
import operator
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
import originals  # noqa: E402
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
S3_DRIVERS = pathlib.Path(os.environ.get("NEO3X_S3_DRIVERS", ""))
NO_PLUGIN = "build/w31probe.so is not built: needs glib-2.0 and qemu-plugin.h"
TOOLS = ("qemu-system-i386", "qemu-img", "tesseract", "mformat", "mcopy", "nasm")


DOS_DISKS = os.environ.get("NEO3X_DOS_DISKS", "")
NO_DOS_DISKS = "set NEO3X_DOS_DISKS to a folder with the setup disks of MS-DOS 6.22 (in test.local.mk)"
NO_DOS = "set NEO3X_DOS_FLOPPY to a boot disk of Windows 98 (in test.local.mk)"


def digests(folder):
    return {p.relative_to(folder): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in sorted(pathlib.Path(folder).rglob("*")) if p.is_file()}


def fresh(name):
    """A new folder in OUT, where one test works"""
    folder = OUT / name
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    return folder


def refvm(*args):
    done = subprocess.run([sys.executable, "-I", str(ROOT / "tools" / "refvm.py"), "--run", str(OUT / "refvm"), *args],
                          capture_output=True, text=True, timeout=300)
    if done.returncode:
        raise AssertionError(f"refvm {' '.join(args)} failed:\n{done.stdout}{done.stderr}")
    return done.stdout


def needs_windows(tests):
    """For a class of tests that install or start Windows 3.1"""
    for is_there, reason in ((all(shutil.which(t) for t in TOOLS), "needs " + ", ".join(TOOLS)),
                             (MEDIA and pathlib.Path(MEDIA).is_dir(), "set NEO3X_WIN31_MEDIA to a folder with the Windows 3.1 disks (in test.local.mk)")):
        tests = unittest.skipUnless(is_there, reason)(tests)
    return tests


@needs_windows
class InstallFromDisks(unittest.TestCase):
    """Together: they look at one installation, which is made for them. Only with --install (run_tests.py); without it
    the installer still makes the Windows of the other tests, whenever it has changed."""
    TOGETHER, ONLY_WITH = True, "install"

    @classmethod
    def setUpClass(cls):
        cls.media_before = digests(MEDIA)
        cls.machine = fresh("install") / "machine"
        neo3x_setup.install([MEDIA], cls.machine, quiet=True)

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

    def test_import_of_the_installed_folder(self):
        source = self.machine / "drive_c" / "WINDOWS"
        imported = fresh("imported") / "machine"
        neo3x_setup.install([source], imported, quiet=True)
        self.assertEqual(digests(imported / "drive_c" / "WINDOWS"), digests(source))
        description = json.loads((imported / "machine.json").read_text())
        self.assertIn("installed Windows folder", description["media"])
        self.assertIn("Program Manager is on the screen", (imported / "setup.log").read_text())


def make_base(folder):
    """An installed Windows, the drivers for the sound cards of the reference PC, and its DOS"""
    neo3x_setup.install([MEDIA], folder / "machine", quiet=True)
    (folder / "sound-drivers").mkdir()
    w31run.sound_drivers(MEDIA, folder / "sound-drivers")
    if DOS_DISKS:
        dosfloppy.boot_floppy(DOS_DISKS, folder / "dos622.img")


def base():
    """What make_base makes, kept until the installer or the disks change"""
    return originals.kept("base", {"setup": originals.digest(ROOT / "setup"), "tool": originals.digest(dosfloppy.__file__),
                                   "media": originals.digest(MEDIA), "dos": DOS_DISKS and originals.digest(DOS_DISKS)}, make_base)


@needs_windows
class ReferencePc(unittest.TestCase):
    """tools/refvm.py with the Windows of a machine; it is no part of neo3x."""
    WHEN_CHANGED = originals.REFERENCE_PC

    @classmethod
    def setUpClass(cls):
        cls.machine = base() / "machine"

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


@needs_windows
@unittest.skipUnless(os.access("/dev/kvm", os.R_OK | os.W_OK), "needs KVM (/dev/kvm)")
@unittest.skipUnless(DOS_DISKS and pathlib.Path(DOS_DISKS).is_dir(), NO_DOS_DISKS)
@unittest.skipUnless(DOS_FLOPPY and pathlib.Path(DOS_FLOPPY).is_file(), NO_DOS)
class WithWindows(unittest.TestCase):
    """neo3x with the user's Windows, beside the original"""
    @classmethod
    def setUpClass(cls):
        made = base()
        cls.machine, cls.sound = made / "machine", sorted((made / "sound-drivers").iterdir())
        # For w31run.run: the original in 386 Enhanced mode, which needs MS-DOS 6.22
        cls.enhanced = {"enhanced": True, "dos": made / "dos622.img"}

    def original(self, name, program, files=(), is_good=lambda text: True, **options):
        """What the original answered to one program, and the folder with its pictures"""
        return originals.record(name, w31run, self.machine, program, files, is_good, **options)

    def copy(self, name, shell=None):
        """Another machine for neo3x with the same Windows"""
        machine = OUT / name
        shutil.rmtree(machine, ignore_errors=True)
        shutil.copytree(self.machine / "drive_c", machine / "drive_c")
        if shell:
            (machine / "drive_c/WINDOWS/SYSTEM.INI").write_text(w31run.shell_ini(self.machine, shell), encoding="cp437",
                                                               newline="\r\n")
        return machine

    def in_each_way(self, folder, program, ways, files=()):
        """{options: (machine, what the program wrote on neo3x, what neo3x said)}"""
        def one(options):
            machine = self.copy(f"{folder}/neo3x{''.join(options)}", shell=program.name)
            for file in (program, *files):
                shutil.copy(file, machine / "drive_c/WINDOWS")
            return machine, *programs.run(machine, program, timeout=300, options=("--size", "640x480", *options))
        with concurrent.futures.ThreadPoolExecutor() as pool:
            return dict(zip(ways, pool.map(one, ways), strict=True))


class AsOnTheOriginal(WithWindows):
    """Against what the original answered and showed. Each test may run in a process of its own."""
    @classmethod
    @functools.cache
    def probe(cls):
        """(what tools/w31probe.py finds out about a short session on the original, its log)"""
        scenario = ("keys alt-f r\nsleep 1\ntype notepad\nkeys ret\nstarted NOTEPAD\nsleep 1\n"
                    "keys alt-f4\nended NOTEPAD\n")

        def make(folder):
            (folder / "scenario.txt").write_text(scenario)
            shown = io.StringIO()
            with contextlib.redirect_stdout(shown):
                w31probe.main(["run", "--machine", str(cls.machine), "--out", str(folder / "w31probe"),
                               "--scenario", str(folder / "scenario.txt")])
            (folder / originals.TEXT).write_text(shown.getvalue(), encoding="cp437")
        made = originals.kept("probe", {"tool": originals.digest(w31probe.__file__), "windows": originals.digest(cls.machine / "drive_c/WINDOWS"),
                                        "scenario": scenario}, make)
        return originals.read(made), made / "w31probe/log.txt"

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

    def drawn_on_the_vga(self, name, folder):
        """One of the programs of WITH_WINDOWS, and what the original answered to it"""
        program = programs.assemble_one(folder, name)
        return program, self.original(f"draws/{name}", program, sound=self.sound if name in programs.WITH_SOUND_CARDS else (), **self.enhanced)

    def draws_as_on_the_original(self, name):
        """GDI, USER, Program Manager and other programs of Windows: every pixel, in many situations."""
        program, original = self.drawn_on_the_vga(name, fresh(f"draws/{name}"))
        # The pictures of draws with 256 colours: test_256_colours
        ways = ((), ("--move-memory",), *(() if name == "draws" else (WITH_256_COLORS,)))
        for options, (machine, written, said) in self.in_each_way(f"draws/{name}", program, ways).items():
            self.assertEqual(said, "exit code 0\n")
            self.assertEqual(written.splitlines(), original.text.splitlines())
            for picture in programs.WITH_WINDOWS[name]:
                with self.subTest(picture=picture, options=options):
                    self.assertEqual(pictures.difference(original.folder / f"{picture}.ppm", machine / f"{picture}.ppm"), "")

    def with_256_colours(self, name):
        """A driver of S3 answers as recorded; and every line and pixel of neo3x is as from it or from the VGA's."""
        if not (os.environ.get("NEO3X_S3_DRIVERS") and pathlib.Path(w31s3.DOSBOX_X).is_file()):
            self.skipTest("needs DOSBox-X (docs/DEVTOOLS.md) and, as NEO3X_S3_DRIVERS in test.local.mk, a folder with an S3 driver")
        folder = fresh(f"256/{name}")
        program = programs.assemble_one(folder, name)
        s3 = originals.record(f"s3/{name}", w31s3, self.machine, program, drivers=S3_DRIVERS)
        if name in programs.WITH_256_COLORS:
            self.assertEqual(s3.text.splitlines(), programs.expected(name, ".256").splitlines())
            return
        names, wrong, areas = programs.WITH_WINDOWS_256[name]
        shown = [s3.folder, *([self.drawn_on_the_vga(name, folder)[1].folder] if name in programs.WITH_WINDOWS else [])]
        machine = self.copy(f"256/{name}/neo3x", shell=program.name)
        shutil.copy(program, machine / "drive_c/WINDOWS")
        written, said = programs.run(machine, program, timeout=90, options=("--size", "640x480", *WITH_256_COLORS))
        self.assertEqual(said, "exit code 0\n")
        pairs = zip(written.splitlines(), s3.text.splitlines(), strict=True)
        self.assertEqual([(number, *pair) for number, pair in enumerate(pairs, 1) if pair[0] != pair[1] and number not in wrong], [])
        for picture in names:
            with self.subTest(picture=picture):
                files = [file / f"{picture}.ppm" for file in shown if (file / f"{picture}.ppm").exists()]
                self.assertEqual(pictures.like_neither(machine / f"{picture}.ppm", *files, but=areas)[:9], [])

    def a_person_can_work(self, name):
        """A session of tests/kernel with the programs of Windows: what they show, and the files that they save"""
        folder = fresh(f"sessions/{name}")
        others = [programs.assemble_one(folder, file, options=("-DWITH_USER",)) for file in programs.SESSION_FILES.get(name, ())]
        made = programs.assemble_one(folder, name)
        quick = programs.assemble_one(folder, name, of="quick", options=("-DQUICK",))

        def measure():
            for _ in range(6):  # it sometimes falls back to DOS after a fault (docs/KERNEL.md)
                found = self.original(f"sessions/{name}", made, others, lambda text: text.endswith("end\n"),
                                      sound=self.sound if name in programs.WITH_SOUND_CARDS else (), **self.enhanced)
                if found.text.endswith("end\n"):
                    break
            return found

        original = measure()
        for options, (machine, written, said) in self.in_each_way(f"sessions/{name}", quick, ((), ("--move-memory",), WITH_256_COLORS), others).items():
            lines = original.text.splitlines()
            if options == WITH_256_COLORS:
                for number, line in programs.SESSION_LINES_256.get(name, {}).items():
                    lines[number - 1] = line
            with self.subTest(options=options):
                self.assertEqual(written.splitlines(), lines)
                if name == "trouble":
                    self.assertRegex(said, r"FAULTY goes on after its mistake in FAULTY\.EXE, segment 1 at [0-9A-F]{4}h")
                elif name == "watson":
                    self.assertRegex(said, r"neo3x: FAULTY was ended: .*\n +in FAULTY\.EXE, segment 1 at [0-9A-F]{4}h")
                else:
                    self.assertEqual(said, "exit code 0\n")
            for picture, areas in programs.SESSIONS[name].items():
                with self.subTest(picture=picture, options=options):
                    self.assertEqual(pictures.difference(original.folder / f"{picture}.ppm", machine / f"{picture}.ppm",
                                                         inverted=True, but=areas), "")
            if name == "panel":
                with self.subTest("the drivers that both have", options=options):
                    self.assertTrue(pictures.part(machine / "printers.ppm", programs.SAME_DRIVERS) ==
                                    pictures.part(original.folder / "printers.ppm", programs.SAME_ON_ORIGINAL), machine / "printers.ppm")

    def on_drives(self, name, folder):
        """A program that asks for disks, and what the original answered: each on a PC of its own, because they take out the CD"""
        program, images = programs.assemble_one(folder, name), programs.make_disks(folder / "images")
        writes = name in (*programs.WRITES_TO_DISKS, "diskwork")
        kind = self.enhanced if writes else {"dos": pathlib.Path(DOS_FLOPPY), "cd": images / f"{programs.CD}.iso"}
        return program, images, writes, self.original(f"drives/{name}", program, disks=images, timeout=150, **kind)

    def drives_answer_as_expected(self, name):
        """What tests/kernel/test_kernel.py compares neo3x with is what the original does."""
        original = self.on_drives(name, fresh(f"drives/{name}"))[-1]
        self.assertEqual(original.text.splitlines(), programs.expected(name).splitlines())

    def drives_look_as_on_the_original(self, name):
        """Floppies that are changed, a CD-ROM drive, the boxes for an empty drive, and File Manager with both"""
        folder = fresh(f"drives/{name}")
        program, images, writes, original = self.on_drives(name, folder)

        def neo3x(options):
            machine = self.copy(f"drives/{name}/neo3x{''.join(options)}", shell=program.name)
            shutil.copy(programs.assemble_one(folder, name, of="quick", options=("-DQUICK",)), machine / "drive_c/WINDOWS")
            own = programs.make_disks(machine / "images")
            before = digests(own)
            result = programs.run(machine, program, timeout=150, images=own, options=(
                "--size", "640x480", *(() if writes else ("--cd", str(own / f"{programs.CD}.iso"))), *options))
            return machine, own, {file for file, digest in digests(own).items() if digest != before[file]}, *result

        with concurrent.futures.ThreadPoolExecutor() as pool:
            ours = {options: pool.submit(neo3x, options) for options in ((), ("--move-memory",))}
        for options, result in ours.items():
            machine, own, changed, written, said = result.result()
            with self.subTest(options=options):
                self.assertEqual(written.splitlines(), original.text.splitlines(), said)
                self.assertEqual(changed, {pathlib.Path("work.img")} if writes else set(), "a CD and a protected disk are never written")
                if writes:
                    self.assertTrue(filecmp.cmp(own / "work.img", own / "first.img", shallow=False), "File Manager's copy of a disk")
            for picture in programs.DISK_SESSIONS[name]:
                with self.subTest(picture=picture, options=options):
                    self.assertEqual(pictures.difference(original.folder / f"{picture}.ppm", machine / f"{picture}.ppm", inverted=True), "")

    def test_windows_starts_again_as_on_the_original(self):
        folder = fresh("restarts")
        program, of_dos = programs.assemble_one(folder, "restarts"), programs.assemble_one(folder, "nothing", "COM")
        expected = self.original("restarts", program, [of_dos]).text
        machine = self.copy("restarts/neo3x", shell=program.name)
        shutil.copy(program, machine / "drive_c/WINDOWS")
        written, said = programs.run(machine, program, timeout=60, options=("--size", "640x480"))
        self.assertEqual(written.splitlines(), expected.splitlines())
        self.assertEqual(said, "exit code 0\nneo3x: before Windows starts again, a program of DOS should run, which neo3x cannot do yet: "
                               "C:\\WINDOWS\\NOTHING.COM one two\n")

    def test_a_cd_with_music(self):
        """MCI plays its tracks with the original's driver, which the installer took from Windows' disks."""
        images = programs.make_disks(fresh("music") / "images")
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
        folder = fresh("coprocessor")
        made = {name: programs.assemble_one(folder, name) for name in programs.WITH_COPROCESSOR}
        original = originals.record_all("coprocessor", w31run, self.machine, list(made.values()), accel="tcg", timeout=120)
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
        report, log = self.probe()
        modules = dict(re.findall(r"(?m)^  (GDI|USER) .* segments (.*)$", report))
        owners = {int(selector, 16): (name, str(number)) for name, selectors in modules.items()
                  for number, selector in enumerate(selectors.split(), 1)}
        logged = w31probe.read_calls(log)
        start = next(number for number, call in enumerate(logged) if call.name == "start:GDI")
        return [(*owners[call.registers["caller_cs"]], f"{call.registers['caller_ip']:04X}", call.name.split(".")[0])
                for call in logged[start:] if call.registers["caller_cs"] in owners and "." in call.name]

    def test_the_original_kernel_answers_the_test_programs_as_expected(self):
        """What neo3x is compared with (tests/kernel/test_kernel.py) is still what KRNL386 does, in Enhanced mode.
        The results in Standard mode are not measured again (decided by the user, 2027-01-01)."""
        made, files = programs.assemble(fresh("programs"))

        def wanted(name, text):
            expected, found = programs.expected_enhanced(name, text)
            for number, line in programs.ON_MS_DOS.get(name, {}).items():
                expected[number - 1] = line
            return expected, found
        del made["timers"]  # vmtest_timing.py
        results = originals.record_all("programs", w31run, self.machine, list(made.values()), files,
                                       {program.name: programs.system_files(program) for program in made.values()},
                                       lambda program, text: operator.eq(*wanted(program.stem.lower(), text)), **self.enhanced)
        for name, program in made.items():
            with self.subTest(program=name):
                expected, found = wanted(name, results[program.name])
                self.assertEqual(found, expected)


def add_tests(what, names, title):
    """One test for each name, so that they can run side by side."""
    def one(name):
        def test(self):
            what(self, name)
        test.__doc__ = what.__doc__
        return test
    for name in names:
        setattr(AsOnTheOriginal, f"test_{title}_{name}", one(name))


add_tests(AsOnTheOriginal.a_person_can_work, programs.SESSIONS, "session")
add_tests(AsOnTheOriginal.draws_as_on_the_original, programs.WITH_WINDOWS, "pictures")
add_tests(AsOnTheOriginal.with_256_colours, (*programs.WITH_256_COLORS, *programs.WITH_WINDOWS_256), "256_colours")
add_tests(AsOnTheOriginal.drives_answer_as_expected, (*programs.WITH_DISKS, *programs.WRITES_TO_DISKS), "drives")
add_tests(AsOnTheOriginal.drives_look_as_on_the_original, programs.DISK_SESSIONS, "drives_session")


if __name__ == "__main__":
    unittest.main()
