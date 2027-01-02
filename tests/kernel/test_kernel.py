# SPDX-License-Identifier: GPL-2.0-or-later
"""Runs the test programs on neo3x: each has to write what it wrote on the
original KRNL386 (expected/), whatever moves in memory meanwhile."""
import difflib
import functools
import os
import pathlib
import re
import shutil
import signal
import struct
import subprocess
import tempfile
import time
import unittest

import disks
import pictures
import programs
import webserver


@unittest.skipUnless(shutil.which("nasm"), "needs nasm")
@unittest.skipUnless(programs.NEO3X.is_file(), f"{programs.NEO3X} is not built")
class ProgramsOnNeo3x(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory(prefix="neo3x-kernel-tests-")
        cls.addClassCleanup(folder.cleanup)
        cls.folder = pathlib.Path(folder.name)
        cls.programs, cls.files = programs.assemble(cls.folder)

    def machine(self, name):
        machine = pathlib.Path(tempfile.mkdtemp(prefix=f"{name}-", dir=self.folder))
        programs.make_machine(machine, self.programs.get(name, self.programs["start"]), self.files)
        return machine

    def neo3x(self, machine, program, *options):
        """Without what programs.run does for a program: only the options given."""
        return subprocess.run([str(programs.NEO3X), "--machine", str(machine), "--program", program, *options],
                              capture_output=True, text=True, timeout=30, stdin=subprocess.DEVNULL)

    def check(self, *options):
        standard = programs.STANDARD[0] in options
        for name, program in self.programs.items():
            if standard and name in programs.ONLY_ENHANCED:
                continue
            with self.subTest(program=name):
                written, said = programs.run(self.machine(name), program, options=options)
                lines = (programs.expected(name).splitlines(), written.splitlines()) if standard else programs.expected_enhanced(name, written)
                if name == "shares" and not standard:  # as on the original with Microsoft's VSHARE.386
                    lines = programs.expected(name, ".driver").splitlines(), written.splitlines()
                difference = "\n".join(difflib.unified_diff(*lines, "original", "neo3x", n=2, lineterm=""))
                self.assertFalse(difference, f"{difference}\n{said}")
                self.assertTrue(said.startswith("exit code 0\n"), said)

    def test_same_results_as_the_original(self):
        self.check(*programs.STANDARD)

    def test_same_results_as_the_original_in_enhanced_mode(self):
        self.check()

    def test_same_results_in_enhanced_mode_while_all_memory_moves(self):
        self.check("--move-memory")

    def with_disks(self, name, *options):
        """What one of the programs that ask for disks wrote, and what neo3x said"""
        images = programs.make_disks(self.folder / "disks")
        before = {file.name: file.read_bytes() for file in images.iterdir()}
        machine = self.machine("start")
        program = shutil.copy(programs.assemble_one(self.folder / "with-disks", name), machine / "drive_c/WINDOWS")
        written, said = programs.run(machine, pathlib.Path(program), options=options, images=images)
        self.assertEqual({file.name: file.read_bytes() for file in images.iterdir()}, before, "neo3x writes to no image")
        return written.splitlines(), said

    def test_drives_as_on_the_original(self):
        """A: with several disks and without one; a CD-ROM drive."""
        for options in ((), ("--move-memory",)):
            for name in programs.WITH_DISKS:
                with self.subTest(program=name, options=options):
                    cd = ("--cd", str(self.folder / "disks" / f"{programs.CD}.iso")) if name == "cds" else ()
                    if cd:
                        programs.make_disks(self.folder / "disks")
                    written, said = self.with_disks(name, *cd, *options)
                    self.assertEqual(written, programs.expected(name).splitlines(), said)
                    self.assertTrue(said.startswith("exit code 0\n"), said)

    def test_floppies_are_written_as_on_the_original(self):
        """Files, folders and labels, a full disk, single sectors and whole tracks; then the images are in order."""
        for options in ((), ("--move-memory",)):
            for name in programs.WRITES_TO_DISKS:
                with self.subTest(program=name, options=options):
                    images = programs.make_disks(self.folder / "written")
                    locked = (images / "locked.img").read_bytes()
                    machine = self.machine("start")
                    program = shutil.copy(programs.assemble_one(self.folder / "with-disks", name), machine / "drive_c/WINDOWS")
                    written, said = programs.run(machine, pathlib.Path(program), options=options, images=images)
                    self.assertEqual(written.splitlines(), programs.expected(name).splitlines(), said)
                    self.assertTrue(said.startswith("exit code 0\n"), said)
                    for image in ("work.img", "small.img"):
                        self.assertEqual(disks.faults(images / image), [], image)
                    self.assertEqual((images / "locked.img").read_bytes(), locked, "a file that is read-only is a protected disk")

    def test_which_folders_are_written(self):
        """A folder is a floppy like an image, and protected if it is read-only; a CD never is written."""
        for option, drive, mode, is_written in (("--floppy", "A", 0o755, True), ("--floppy", "A", 0o555, False), ("--cd", "D", 0o755, False)):
            with self.subTest(option=option, mode=oct(mode)):
                folder = pathlib.Path(tempfile.mkdtemp(dir=self.folder))
                folder.chmod(mode)
                machine = self.machine("start")
                program = programs.assemble_one(machine / "drive_c", "hasshare", of="WINDOWS", options=(f"-DDRIVE='{drive}'",))
                _, said = programs.run(machine, program, options=(option, str(folder)))
                self.assertEqual([file.name for file in folder.iterdir()], ["LOCKED.TMP"] if is_written else [], said)
                folder.chmod(0o755)

    def test_tables_of_windows_cannot_be_freed(self):
        """Not by a program that takes them for its own memory, as one does after a mistake."""
        machine = self.machine("modules")
        program = programs.assemble_one(machine / "drive_c", "greedy", of="WINDOWS")
        written, said = programs.run(machine, program)
        self.assertEqual([line for line in written.splitlines() if not line.startswith((" ", "LIBONE"))],
                         ["GlobalFree=0000", "FreeSelector=0000", "FreeResource=0000", "GlobalFree=0000", "LoadLibrary again=0000", "end"])
        self.assertTrue(said.startswith("exit code 0\n"), said)
        self.assertEqual(len(re.findall(r"wanted to free the table of LIBONE, handle [0-9A-F]{4}h, which Windows still needs", said)), 3, said)

    def test_a_program_finds_the_files_beside_it(self):
        """As when Program Manager starts it: its folder is the current one."""
        machine = self.machine("exported")
        windows, own = machine / "drive_c/WINDOWS", machine / "drive_c/APPS/OWN"
        own.mkdir(parents=True)
        for name in ("EXPORTED.EXE", "LIBEXP.DLL"):
            (windows / name).rename(own / name)
        done = self.neo3x(machine, "C:\\APPS\\OWN\\EXPORTED.EXE", "--headless", "--kernel-only")
        self.assertEqual((done.returncode, done.stderr), (0, ""))

    def test_errors_of_the_coprocessor(self):
        """They are interrupt 75h, for a program that has a function there."""
        machine = self.machine("start")
        program = programs.assemble_one(machine / "drive_c", "latch", of="WINDOWS")
        self.assertEqual(programs.run(machine, program), (programs.expected("latch"), "exit code 0\n"))

    def with_network(self, name, program, *options):
        machine = pathlib.Path(tempfile.mkdtemp(prefix=f"{name}-", dir=self.folder))
        programs.make_machine(machine, program, [])
        return programs.run(machine, program, options=options)

    def test_windows_sockets(self):
        """WINSOCK.DLL: each function, each error, and the messages, as the specification has them."""
        for name in programs.WITH_NETWORK:
            program = programs.assemble_with_postbox(self.folder / "network", name)
            for options in ((), ("--move-memory",)):
                with self.subTest(program=name, options=options):
                    written, said = self.with_network(name, program, "--network", *options)
                    self.assertEqual(written.splitlines(), programs.expected(name).splitlines(), said)
                    self.assertEqual(said, "exit code 0\n")

    def test_no_network_without_the_option(self):
        program = programs.assemble_with_postbox(self.folder / "offline", "sockets", "-DOFFLINE")
        written, said = self.with_network("offline", program)
        self.assertEqual(written.splitlines()[-3:], ["WSAStartup 1.0=276B", "socket=FFFF", "    its error=276D"])
        self.assertEqual(said, "exit code 0\nneo3x: SOCKETS wants to use the network, which neo3x does not allow without the option --network\n")

    def test_a_file_from_a_web_server(self):
        """By its name, with calls that wait and with messages, while the server takes its time."""
        page = bytes(range(251)) * 100
        with webserver.serve({"/page": page}, pause=0.05) as port:
            program, expected = programs.assemble_fetch(functools.partial(programs.assemble_with_postbox, self.folder / "fetch", "fetch"), port, page)
            written, said = self.with_network("fetch", program, "--network")
        self.assertEqual([line for line in written.splitlines() if "received" in line or "sum" in line], expected, written)
        self.assertEqual(said, "exit code 0\n")

    def test_windows_starts_again(self):
        """At once, and after what Microsoft's setup toolkit left to do."""
        machine = self.machine("start")
        program = programs.assemble_one(machine / "drive_c", "again", of="WINDOWS")
        written, said = programs.run(machine, program)
        self.assertEqual((written.splitlines(), said), (programs.expected("again").splitlines(), "exit code 0\n"))

    def sums(self, drive, *options):
        """[length, sum, length, sum] of the two files that sums.asm reads"""
        machine = self.machine("start")
        program = programs.assemble_one(machine / "drive_c", "sums", of="WINDOWS", options=(f"-DDRIVE='{drive}'",))
        written, said = programs.run(machine, program, options=options)
        self.assertEqual(said, "exit code 0\n")
        return [int(line.partition("=")[2], 16) for line in written.splitlines()]

    def test_floppies_of_every_size(self):
        """Also those of DOS 1, which do not say how large they are, a file in pieces, and a damaged image."""
        folder = self.folder / "sizes"
        folder.mkdir()
        big, deep = bytes(range(251)) * 400, b"deep" * 300
        expected = [len(big), sum(big) & 0xFFFF, len(deep), sum(deep) & 0xFFFF]
        for size in (160, 180, 320, 360, 720, 1200, 1440, 2880):
            image = disks.floppy(folder / f"{size}.img", "SIZE", {"GAP1.TXT": b"x" * 3000, "OLD.TXT": b"y" * 3000}, kilobytes=size)
            disks.fat.mtools("mdel", "-i", image, "::GAP1.TXT")  # so that the next file has two pieces
            disks.fat.make_dir(image, 0, "SUB")
            disks.fat.write_file(image, 0, "BIG.BIN", big)
            disks.fat.write_file(image, 0, "SUB\\DEEP.TXT", deep)
            with self.subTest(kilobytes=size):
                self.assertEqual(self.sums("A", "--floppy", str(image)), expected)
            without = folder / f"{size}-old.img"
            without.write_bytes(bytes(512) + image.read_bytes()[512:])
            with self.subTest(kilobytes=size, first_sector="empty"):
                self.assertEqual(self.sums("A", "--floppy", str(without)), expected)
        cut = folder / "cut.img"
        cut.write_bytes(disks.floppy(folder / "whole.img", "CUT", {"BIG.BIN": b"\1" * 200000}).read_bytes()[:350 * 512])
        self.assertEqual(self.sums("A", "--floppy", str(cut))[:2], [200000, (350 - 33) * 512 & 0xFFFF], "what is missing is read as zeros")
        whole = bytearray((folder / "1440.img").read_bytes())
        whole[512 * 3:512 * 9] = b"\x22\x20\x02" * (512 * 2)  # every cluster is followed by number 34
        circle = folder / "circle.img"
        circle.write_bytes(whole)
        self.sums("A", "--floppy", str(circle))  # it comes to an end

    def test_cd_images_of_every_kind(self):
        folder = self.folder / "cds"
        folder.mkdir()
        big, deep = bytes(range(251)) * 400, b"deep" * 300
        expected = [len(big), sum(big) & 0xFFFF, len(deep), sum(deep) & 0xFFFF]
        data = disks.iso("KINDS", {"BIG.BIN": big, "SUB\\DEEP.TXT": deep})
        music = disks.sound(2, 300)
        images = {"plain.iso": data, "plain.bin": data, "raw.bin": disks.raw(data, 16), "mode2.img": disks.raw(data, 24, mode=2),
                  "subcodes.mdf": disks.raw(data, 16, 2448), "short.bin": disks.raw(data, 8, 2336),
                  "one.bin": disks.raw(data, 16) + bytes(disks.RAW_SECTOR * 150) + music}
        for name, contents in images.items():
            (folder / name).write_bytes(contents)
        minutes = f"{len(data) // 2048 // 75 // 60:02}:{len(data) // 2048 // 75 % 60:02}:{len(data) // 2048 % 75:02}"
        after = f"{(len(data) // 2048 + 150) // 75 // 60:02}:{(len(data) // 2048 + 150) // 75 % 60:02}:{len(data) // 2048 % 75:02}"
        sheets = {"raw.cue": 'FILE "RAW.BIN" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n',
                  "mode2.cue": "FILE mode2.img BINARY\r\nTRACK 01 MODE2/2352\r\nINDEX 01 00:00:00\r\n",
                  "one.cue": f'REM all in one\nFILE "one.bin" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n'
                             f"  TRACK 02 AUDIO\n    INDEX 00 {minutes}\n    INDEX 01 {after}\n"}
        for name, text in sheets.items():
            (folder / name).write_text(text)
        for name in (*(name for name in images if name != "one.bin"), *sheets):
            with self.subTest(image=name):
                self.assertEqual(self.sums("D", "--cd", str(folder / name)), expected)
        own = folder / "folder"
        (own / "Sub").mkdir(parents=True)
        (own / "big.bin").write_bytes(big)
        (own / "Sub/deep.txt").write_bytes(deep)
        for drive, option in (("D", "--cd"), ("A", "--floppy")):
            with self.subTest(folder=option):
                self.assertEqual(self.sums(drive, option, str(own)), expected)
        with self.subTest(folder="--drive"):
            self.assertEqual(self.sums("F", "--drive", f"F={own}"), expected)
        for text, reason in (("TRACK 01 AUDIO\n", "a track comes before the name of a file"), ("REM nothing\n", "it names no track"),
                             ('FILE "one.bin" MP3\n', "a file of the kind MP3"), ('FILE "raw.bin" WAVE\n', "is no .WAV file with the sound of a CD"),
                             ('FILE "raw.bin" BINARY\nTRACK 01 MODE1/9\n', "of the kind MODE1/9"),
                             ('FILE "raw.bin" BINARY\nTRACK 01 AUDIO\nINDEX 01 x\n', "this line has no time: INDEX 01 x")):
            (folder / "bad.cue").write_text(text)
            done = self.neo3x(self.machine("start"), "START.EXE", "--kernel-only", "--cd", str(folder / "bad.cue"))
            with self.subTest(sheet=text):
                self.assertEqual(done.returncode, 2)
                self.assertIn(reason, done.stderr)

    def test_disks_that_cannot_be_used(self):
        machine = self.machine("start")
        script, text, small = machine / "a.img", machine / "text.img", machine / "small.cue"
        script.write_bytes(b"x")
        text.write_bytes(b"no floppy" * 200000)
        small.write_text('FILE "nothere.bin" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\n')
        drive = "the letter of a drive from D to Z, = and a folder have to come after it"
        for options, reason in (
                (("--floppy", "/nothere.img"), "cannot use /nothere.img as a floppy: No such file or directory"),
                (("--floppy", str(script)), "it has 1 bytes, and the images of floppies have 160 KB to 3 MB"),
                (("--floppy", str(text)), "it does not begin like a floppy of DOS"),
                (("--cd", "/nothere.iso"), "cannot use /nothere.iso as a CD: No such file or directory"),
                (("--cd", str(text)), "there are no files in it that DOS can read (ISO 9660)"),
                (("--cd", str(small)), f"it names {machine}/nothere.bin: No such file or directory"),
                (("--drive", str(machine)), drive), (("--drive", f"C={machine}"), drive), (("--drive", f"1={machine}"), drive),
                (("--drive", "E=/nothere"), "there is no folder /nothere"),
                (("--drive", f"E={machine}", "--drive", f"e={machine}"), "there is a drive E: already")):
            with self.subTest(options=options):
                done = self.neo3x(machine, "START.EXE", "--kernel-only", *options)
                self.assertEqual(done.returncode, 2)
                self.assertIn(reason, done.stderr)

    def test_the_display_driver_with_256_colours(self):
        for name, others in programs.WITH_256_COLORS.items():
            program = programs.assemble_one(self.folder / "256", name)
            machine = self.folder / f"256-{name}"
            programs.make_machine(machine, program, self.files)
            s3 = programs.expected(name, ".256").splitlines()
            vga = programs.expected(name).splitlines() if name in self.programs else s3
            for options in ((), ("--move-memory",)):
                with self.subTest(program=name, options=options):
                    written, said = programs.run(machine, program, options=("--colors", "256", *options))
                    self.assertEqual(said, "exit code 0\n")
                    lines = written.splitlines()
                    self.assertEqual(len(lines), len(s3))
                    self.assertEqual([(number, line) for number, line in enumerate(lines, 1)
                                      if line not in (s3[number - 1], vga[number - 1]) and number not in others], [])

    def test_programs_that_cannot_start(self):
        machine = self.machine("start")
        windows = machine / "drive_c/WINDOWS"
        for name, error in (("NOTHERE.EXE", "error 2"), ("WIN.INI", "error 20"), ("LIBBAD.DLL", "is a library")):
            _, said = programs.run(machine, windows / name)
            self.assertTrue(said.startswith("exit code 1\n"), said)
            self.assertIn(error, said)

    def why_not_started(self, machine, program):
        """What neo3x says, without "cannot start NAME: "."""
        done = self.neo3x(machine, program, "--kernel-only")
        start = f"neo3x: cannot start {program}: "
        self.assertEqual((done.returncode, done.stderr[:len(start)]), (1, start), done.stderr)
        return done.stderr[len(start):]

    def test_the_reason_why_a_file_is_not_found(self):
        machine = self.machine("start")
        drive_c = machine / "drive_c"
        for program, reason in (
                (r"C:\WINDOWS\NAME.EXE", f"there is no such file (on Linux: {drive_c}/WINDOWS/NAME.EXE)"),
                ("NAME.EXE", f"there is no file C:\\WINDOWS\\NAME.EXE (on Linux: {drive_c}/WINDOWS/NAME.EXE), "
                             r"and none of that name in C:\WINDOWS or C:\WINDOWS\SYSTEM"),
                (r"C:\NO\X.EXE", rf"a folder in C:\NO\X.EXE does not exist (on Linux: {drive_c}/NO)"),
                (r"D:\X.EXE", "there is no drive D:"),
                (r"A:\X.EXE", "there is no disk in drive A:"),
                (r"C:\WINDOWS", r"C:\WINDOWS is a folder")):
            self.assertIn(reason, self.why_not_started(machine, program))
        for program in ("C:WINDOWSSTART.EXE", "/home/START.EXE"):  # a path without quotes, and one of Linux
            self.assertIn("in single quotes", self.why_not_started(machine, program))

    def test_the_reason_why_a_file_is_refused(self):
        machine = self.machine("start")
        windows = machine / "drive_c/WINDOWS"
        good = self.programs["start"].read_bytes()
        header = struct.unpack_from("<I", good, 0x3c)[0]

        def changed(at, data):
            return good[:at] + data + good[at + len(data):]

        for content, reason in (
                (b"", "it is not a Windows program"),
                (b"[windows]\r\n" * 20, "it is not a Windows program"),
                (changed(0x18, b"\x1c\0"), "it is a DOS program"),
                (changed(header, b"PE"), "it is a program for 32-bit Windows"),
                (changed(header, b"LE"), "it is a virtual device driver"),
                (changed(header + 0x0d, bytes([good[header + 0x0d] | 0x20])), "marked as faulty"),
                (good[:len(good) - 16], "cannot be loaded: the file ends before it does")):
            (windows / "CHANGED.EXE").write_bytes(content)
            with self.subTest(reason=reason):
                self.assertIn(reason, self.why_not_started(machine, "CHANGED.EXE"))

    def test_the_library_that_is_missing_is_named(self):
        machine = self.machine("start")
        windows = machine / "drive_c/WINDOWS"
        (windows / "LIBONE.DLL").unlink()
        self.assertIn("it needs the library LIBONE.DLL, which is not in C:\\WINDOWS or C:\\WINDOWS\\SYSTEM",
                      self.why_not_started(machine, "BROKEN.EXE"))
        shutil.copy(windows / "LIBMISS.DLL", windows / "LIBONE.DLL")
        self.assertIn("it needs C:\\WINDOWS\\LIBONE.DLL, which cannot be loaded: it needs the library MISSING.DLL",
                      self.why_not_started(machine, "BROKEN.EXE"))
        program = (windows / "BROKEN.EXE").read_bytes()
        (windows / "DRAWS.EXE").write_bytes(program.replace(b"\x06LIBONE", b"\x04USER\0\0"))
        self.assertIn("it needs USER, a part of Windows that was not started, because of --kernel-only",
                      self.why_not_started(machine, "DRAWS.EXE"))

    def test_libraries_of_programs_for_windows_2(self):
        """Their files end in .EXE, and no others are found. Programs for Windows 3 find only those that end in .DLL.
        Measured on the original, which first warns the user of a program for Windows 2."""
        def make(name, source, extension="EXE", **values):
            options = [f"-D{key}={value}" if value else f"-D{key}" for key, value in values.items()]
            return programs.assemble_one(self.folder / "old", source, extension, module=name, options=options)
        libraries = [make("LIBOLD", "libexe"), make("LIBNEW", "libexe", "DLL"),
                     make("LIBBOTH", "libexe", SAYS="0xeeee"), make("LIBBOTH", "libexe", "DLL", SAYS="0xdddd")]
        old = {"FOR_WINDOWS_2": ""}
        for library, values, answer in (("LIBOLD", old, "1111"), ("LIBBOTH", old, "EEEE"), ("LIBNEW", old, None),
                                        ("LIBNEW", {}, "1111"), ("LIBBOTH", {}, "DDDD"), ("LIBOLD", {}, None)):
            with self.subTest(library=library, windows=2 if values else 3):
                program = make("USER2" if values else "USER3", "useexe", LIBRARY_NAME=f"'{library}'", **values)
                machine = self.folder / f"machine-{library}-{len(values)}"
                programs.make_machine(machine, program, libraries)
                written, said = programs.run(machine, program)
                if answer:
                    self.assertIn(f"its library says={answer}", written, said)
                else:
                    self.assertEqual(written, "")
                    self.assertIn(f"it needs the library {library}.{'EXE' if values else 'DLL'}, which is not in", said)

    def test_share_needs_no_line_in_a_start_file(self):
        """In Enhanced mode it is always there, in Standard mode never: the lines of setup programs change nothing."""
        program = programs.assemble_one(self.folder / "share", "hasshare")
        lines = (("AUTOEXEC.BAT", ""), ("AUTOEXEC.BAT", "@loadhigh C:\\DOS\\SHARE.EXE /l:500 /f:5100"), ("WINDOWS/SYSTEM.INI", "[386Enh]\ndevice=vshare.386"))
        for number, (file, line) in enumerate(lines):
            for options, there in (((), 1), (programs.STANDARD, 0)):
                with self.subTest(line=line, options=options):
                    machine = self.folder / f"machine-share-{number}-{there}"
                    programs.make_machine(machine, program, [])
                    with open(machine / "drive_c" / file, "a", newline="\r\n") as out:
                        out.write(f"{line}\n")
                    written, said = programs.run(machine, program, options=options)
                    self.assertEqual(written, f"SHARE is there={there:04X}\n", said)
                    self.assertEqual(said, "exit code 0\n")

    def test_folders_in_path_are_searched(self):
        """C:\\AUTOEXEC.BAT sets PATH, as setup programs change it, and other variables."""
        library = programs.assemble_one(self.folder / "path", "libexe", "DLL", module="LIBFAR")
        program = programs.assemble_one(self.folder / "path", "useexe", module="USEFAR", options=["-DLIBRARY_NAME='LIBFAR'"])
        for lines, found in ((["@ECHO OFF", "set Extra=c:\\extra", "  PATH=%PATH%;%EXTRA%\\", "WIN"], True), (["REM PATH C:\\EXTRA"], False)):
            with self.subTest(lines=lines):
                machine = self.folder / f"machine-path-{found}"
                programs.make_machine(machine, program, [])
                (machine / "drive_c/EXTRA").mkdir()
                shutil.copy(library, machine / "drive_c/EXTRA")
                (machine / "drive_c/AUTOEXEC.BAT").write_text("\n".join(lines) + "\n", newline="\r\n")
                written, said = programs.run(machine, program)
                self.assertEqual("its library says=1111" in written, found, said)

    def test_all_libraries_that_are_missing_are_listed(self):
        """Each once, with the first file that needs it. (The boxes: program boxes.)"""
        self.assertIn("it needs the library FIRST.DLL, which is not in C:\\WINDOWS or C:\\WINDOWS\\SYSTEM\n"
                      "       3 libraries are missing:\n"
                      "         FIRST.DLL, for C:\\WINDOWS\\SEVERAL.EXE\n"
                      "         MISSING.DLL, for C:\\WINDOWS\\LIBMISS.DLL\n"
                      "         LAST.DLL, for C:\\WINDOWS\\SEVERAL.EXE",
                      self.why_not_started(self.machine("start"), "SEVERAL.EXE"))

    def test_what_a_running_program_misses(self):
        machine = self.machine("start")
        _, said = programs.run(machine, machine / "drive_c/WINDOWS/BROKEN.EXE")
        place = r"BROKEN \(BROKEN\.EXE, segment 1 at [0-9A-F]{4}h\)"
        for message in (
                r"needs the function NOTHERE of C:\\WINDOWS\\LIBONE\.DLL, which is not there",
                r"needs the function 77 of C:\\WINDOWS\\LIBONE\.DLL, which is not there",
                place + r" called INT 31h \(DPMI\) function 0A00h, which neo3x does not have",
                place + r" called INT 21h \(DOS\) function EF00h, which neo3x does not have",
                r"BROKEN could not load NOTHERE\.EXE: there is no file C:\\WINDOWS\\NOTHERE\.EXE",
                r"BROKEN was ended: it used a hardware port.*\n +in BROKEN\.EXE, segment 1 at [0-9A-F]{4}h\n"
                r"( +called from BROKEN\.EXE, segment 1 at [0-9A-F]{4}h\n){2} +exception 13,",
                place + r" was ended: it called a function that was missing when it was loaded"):
            self.assertRegex(said, message)

    def test_an_error_that_user_does_not_show(self):
        """USER shows no box for a program that is still starting: the one that started it does."""
        machine = self.machine("boxes")
        written, said = programs.run(machine, machine / "drive_c/WINDOWS/UNSEEN.EXE")
        boxes = re.findall(r"USER SysErrorBox\n while in=(\w+)\n(?: argument=\w+\n){3} text=(.*)\n title=(.*)\n", written.split("started")[0])
        self.assertEqual(boxes, [("FAULTY", "Call to Undefined Dynalink", "Application Error"),
                                 ("UNSEEN", r"FAULTY ended while it was starting.\0A\0ACall to Undefined Dynalink",
                                  "Application Error")], written + said)

    def test_such_an_error_has_the_whole_box_for_its_text(self):
        """USER's box has three lines. Of a fault's text the original, too, cuts off the last one."""
        machine = self.machine("boxes")
        written, said = programs.run(machine, machine / "drive_c/WINDOWS/UNSEEN.EXE")
        boxes = re.findall(r" while in=UNSEEN\n(?: argument=\w+\n){3} text=(.*)\n title=(.*)\n", written.split("started")[1])
        shown = {title: text for text, title in boxes if title.endswith(" ended while it was starting")}
        self.assertEqual(sorted(title.split()[0] for title in shown), ["FAULTY", "UNSEEN"], written + said)
        self.assertRegex(shown["FAULTY ended while it was starting"],
                         r"^FAULTY caused a General Protection Fault in\\0Amodule FAULTY\.EXE at 0001:[0-9A-F]{4}\."
                         r"\\0A\\0AChoose close\. FAULTY will close\.$")
        self.assertEqual(shown["UNSEEN ended while it was starting"], r"one\0Atwo\0Athree")

    def test_a_program_that_writes_over_kernels_data(self):
        """The lists in its segment lead nowhere then: KERNEL ends its search, and says what it found."""
        machine = self.machine("start")
        written, said = programs.run(machine, machine / "drive_c/WINDOWS/DAMAGES.EXE")
        self.assertEqual(written.splitlines(), ["FindAtom=0000", "AddAtom=0000", "FindAtom of the second=0000",
                                                "DeleteAtom=FFFF", "AddAtom with a wrong table=0000", "KERNEL's words are as they were",
                                                "LocalAlloc=0000", "end"])
        for what in ("atom table", "local heap"):
            self.assertEqual(len(re.findall(
                rf"neo3x: the {what} in segment [0-9A-F]{{4}}h of DAMAGES\.EXE is damaged: something wrote over it at "
                r"[0-9A-F]{4}h; KERNEL leaves out what comes after that\n"
                r" +found when DAMAGES \(DAMAGES\.EXE, segment 1 at [0-9A-F]{4}h\) called KERNEL\n", said)), 1, said)

    def test_a_fault_is_described(self):
        _, said = programs.run(self.machine("faults"), self.programs["faults"])
        self.assertRegex(said, r"TASKB was ended: it used an address outside a segment.*general protection fault\)\n"
                               r" +in TASKB\.EXE, segment 1 at [0-9A-F]{4}h\n +exception 13, error code 0000 at ")

    def test_wrong_options_are_named(self):
        for options, reason in ((["--foo"], "there is no option --foo"), (["--machine"], "--machine needs a value"),
                                (["--program", "X"], "--machine DIR is missing"),
                                (["--machine", "/", "--kernel-only"], "--kernel-only needs --program PATH"),
                                (["--machine", "/", "--program", "X"], "it has no folder drive_c"),
                                (["--machine", "/nothere", "--program", "X"], "there is no such folder")):
            done = subprocess.run([str(programs.NEO3X), *options], capture_output=True, text=True, timeout=30)
            self.assertEqual(done.returncode, 2)
            self.assertIn(reason, done.stderr)

    def test_the_size_of_the_screen(self):
        machine = self.machine("start")
        for size in ("639x480", "640x479", "4097x480", "640x4097", "800", "800x600x2", "800 x", "-800x600"):
            done = self.neo3x(machine, "START.EXE", "--kernel-only", "--size", size)
            self.assertEqual(done.returncode, 2)
            self.assertIn(f"--size {size}: a size is, for example, 800x600; at least 640x480 and at most 4096x4096",
                          done.stderr)
        for options, size in (((), (1024, 768)), (("--size", "640x480"), (640, 480)), (("--size", "1280x1024"), (1280, 1024))):
            self.assertEqual(self.picture(machine, "", *options), (*size, [bytes(3)] * (size[0] * size[1])))

    def picture(self, machine, lines, *options):
        """The screen of a program that draws nothing, after these lines of an input script"""
        script, picture = machine / "input.txt", machine / "screen.ppm"
        picture.unlink(missing_ok=True)
        script.write_text(f"{lines}idle\npicture {picture}\nquit\n")
        done = self.neo3x(machine, "WAITKEY.EXE", "--kernel-only", "--input-script", str(script), *options)
        self.assertEqual((done.returncode, done.stderr), (0, ""), "quit ends neo3x, whatever runs")
        return pictures.read(picture)

    def test_a_program_that_waits_for_ever_is_reported(self):
        """No timer runs, and it did not ask for the keyboard or the mouse."""
        machine = self.machine("start")
        written, said = programs.run(machine, machine / "drive_c/WINDOWS/WAITS.EXE")
        self.assertEqual(written, "it waits\n")
        self.assertTrue(said.startswith("exit code 1\n"), said)
        self.assertIn("every task waits for an event (WAITS), and nothing can send one: no timer runs, "
                      "and no program asked for the keyboard or the mouse", said)

    def test_whatever_ends_neo3x_the_settings_are_written(self):
        """A program has just changed a setting, and the disk is slow."""
        for end, code in (("quit", 0), ("no more input", 1), (signal.SIGINT, -signal.SIGINT), (signal.SIGTERM, -signal.SIGTERM),
                          (signal.SIGHUP, -signal.SIGHUP)):
            machine = self.machine("start")
            result = machine / "drive_c/RESULT.TXT"
            with self.subTest(end=end), subprocess.Popen(
                    [str(programs.NEO3X), "--machine", str(machine), "--program", "WAITKEY.EXE", "--kernel-only", "--input-script",
                     "-"], stdin=subprocess.PIPE, stderr=subprocess.DEVNULL,
                    env={**os.environ, "LD_PRELOAD": str(programs.NEO3X.with_name("libslow_disk.so"))}) as process:
                while not (result.exists() and "it waits" in result.read_text()):
                    self.assertIsNone(process.poll())
                    time.sleep(0.01)
                self.assertNotIn("Kept", (machine / "drive_c/WINDOWS/WIN.INI").read_text(), "it is still being written")
                if isinstance(end, signal.Signals):
                    process.send_signal(end)
                else:
                    process.stdin.write(b"quit\n" if end == "quit" else b"")
                    process.stdin.close()
                self.assertEqual(process.wait(timeout=30), code)
                self.assertIn("[Test]\nKept=yes", (machine / "drive_c/WINDOWS/WIN.INI").read_text())

    def test_a_program_waits_for_a_key_only_while_one_can_come(self):
        """The input ends, but the program waits for more."""
        machine = self.machine("start")
        script = machine / "keys.txt"
        script.write_text("keys 1E 9E\n")
        done = self.neo3x(machine, "WAITKEY.EXE", "--kernel-only", "--input-script", str(script))
        self.assertEqual(done.returncode, 1, done.stderr)
        self.assertEqual((machine / "drive_c/RESULT.TXT").read_text(), "it waits\na key=0041\na key=8041\n")
        self.assertIn("every task waits for an event (WAITKEY), and nothing can send one: no timer runs, "
                      "and there is no more input from the keyboard and the mouse", done.stderr)

    def test_keys_wait_for_a_program_that_takes_them_late(self):
        machine = self.machine("start")
        late = programs.assemble_one(self.folder / "late", "waitkey", options=("-DLATE=5",))
        shutil.copy(late, machine / "drive_c/WINDOWS")
        script = machine / "keys.txt"
        script.write_text("keys 1E 9E\n")
        self.neo3x(machine, "WAITKEY.EXE", "--kernel-only", "--input-script", str(script))
        self.assertEqual((machine / "drive_c/RESULT.TXT").read_text(), "it waits\na key=0041\na key=8041\n")

    def test_toolhelp_is_neo3xs_own_and_whole(self):
        """The file is none that could be loaded, and in a folder of the program's."""
        machine = self.machine("start")
        own = machine / "drive_c/OWN"
        own.mkdir()
        (own / "TOOLHELP.DLL").write_text("not a library")
        written, said = programs.run(machine, machine / "drive_c/WINDOWS/WHOLE.EXE")
        self.assertEqual(written, "loaded=0001\nfunctions=0022\none by its name=0001\nend\n", said)

    def test_lines_of_the_input_script_that_say_nothing_known(self):
        machine = self.machine("start")
        script = machine / "input.txt"
        for line, reason in (("keys 1E XY", '"XY" is not a hexadecimal number'), ("keys 1234", "a scan code is 01 to FF"),
                             ("mouse 5", 'after "mouse" come two numbers'), ("mouse 40000 0", "cannot move that far"),
                             ("mouse 5 1x", '"1x" is not a number'), ("buttons 4", 'after "buttons" comes one number'),
                             ("pointer 5", 'after "pointer" come two numbers'), ("idle 5", 'after "idle" comes nothing'),
                             ("picture", 'after "picture" comes the name of the file'),
                             ("wheel 1", 'there is no command "wheel", only keys, mouse, pointer, buttons, joystick, '
                                         'disk, next-disk, eject, idle, picture and quit'),
                             ("disk", 'after "disk" comes an image or a folder'), ("next-disk 2", 'after "next-disk" comes nothing'),
                             ("joystick 1 2", 'after "joystick" come three numbers')):
            script.write_text(f"\n{line}\nkeys 1E 9E\n")
            done = self.neo3x(machine, "WAITKEY.EXE", "--kernel-only", "--input-script", str(script))
            with self.subTest(line=line):
                self.assertIn(f"neo3x: line 2 of the input script {script} was left out: ", done.stderr)
                self.assertIn(reason, done.stderr)
                self.assertIn("a key=0041", (machine / "drive_c/RESULT.TXT").read_text(), "the next line counts")
        script.write_text("picture /nothere/screen.ppm\nkeys 1E 9E\n")
        done = self.neo3x(machine, "WAITKEY.EXE", "--kernel-only", "--input-script", str(script))
        self.assertIn(f"line 1 of the input script {script}: cannot write the picture /nothere/screen.ppm: "
                      "No such file or directory", done.stderr)
        script.write_text("disk /nothere/a.img\neject C\nkeys 1E 9E\n")
        done = self.neo3x(machine, "WAITKEY.EXE", "--kernel-only", "--input-script", str(script))
        self.assertIn(f"line 1 of the input script {script}: cannot use /nothere/a.img as a CD: No such file or directory", done.stderr)
        self.assertIn(f"line 2 of the input script {script}: C is no drive with a disk that can be taken out", done.stderr)
        done = self.neo3x(machine, "WAITKEY.EXE", "--kernel-only", "--input-script", "/nothere")
        self.assertEqual(done.returncode, 2)
        self.assertIn("cannot read the input script /nothere: No such file or directory", done.stderr)

    def test_a_missing_part_of_windows_is_named(self):
        machine = self.machine("boot")
        system = machine / "drive_c/WINDOWS/SYSTEM"
        (system / "USER.EXE").unlink()
        done = self.neo3x(machine, "BOOT.EXE", "--headless")
        self.assertEqual(done.returncode, 1)
        self.assertIn(r"cannot start Windows, because of its part C:\WINDOWS\SYSTEM\USER.EXE: there is no such file",
                      done.stderr)

    def test_the_display_driver_has_the_pictures_of_the_users_file(self):
        """Its functions are neo3x's own; its resources come from the file that SYSTEM.INI names."""
        machine = self.machine("start")
        windows, result = machine / "drive_c/WINDOWS", machine / "drive_c/RESULT.TXT"
        done = self.neo3x(machine, "ASKDISP.EXE", "--kernel-only")
        self.assertEqual((done.returncode, done.stderr), (0, ""))
        self.assertIn("#1 #10 is not there\n", result.read_text(), "no such file, no resources")

        result.unlink()
        shutil.copy(self.programs["resource"], windows / "SYSTEM/PICTURES.DRV")
        with open(windows / "SYSTEM.INI", "a", newline="\r\n") as ini:
            ini.write("display.drv=pictures.drv\n")
        self.assertEqual(self.neo3x(machine, "ASKDISP.EXE", "--kernel-only").returncode, 0)
        self.assertEqual(result.read_text().splitlines(), [
            "#1 #10: length=0030", " begins with=" + b"data of ".hex().upper(),
            "SECOND #10: length=0070", " begins with=" + b"data of ".hex().upper(),
            "#7 #10: length=0010", " begins with=" + b"third".hex().upper(),
            "#1 MYTYPE: length=03F0", " begins with=" + b"fourfour".hex().upper(), "the driver answers"])

    def test_a_library_that_refuses_is_shown_with_the_calls_before(self):
        done = self.neo3x(self.machine("modules"), "MODULES.EXE", "--kernel-only")
        said = done.stderr.partition("neo3x: C:\\WINDOWS\\LIBBAD.DLL refused to start\n")[2].splitlines()
        self.assertEqual(said[0], "       The last calls of KERNEL and the drivers before that:")
        for line in said[1:17]:
            self.assertRegex(line, r"^         \w+\.\w+, segment \d+ at [0-9A-F]{4}h: KERNEL\.\w+( [0-9A-F]{4})* "
                                   r"(-> AX=[0-9A-F]{4} DX=[0-9A-F]{4}|\(has not returned\))$")
        self.assertIn("KERNEL.LOADLIBRARY", said[16], "the call that failed is the last one")
        self.assertIn("--trace", said[17])
        self.assertIn("MODULES could not load LIBBAD.DLL: C:\\WINDOWS\\LIBBAD.DLL refused to start", said[18])

    def test_an_argument_that_a_function_refuses_is_named(self):
        """What USER and GDI tell KERNEL of a bad argument (K327): the function, the value and the place."""
        done = self.neo3x(self.machine("errors"), "ERRORS.EXE", "--kernel-only")
        self.assertRegex(done.stderr, r"neo3x: ERRORS called ERRORS\.REFUSES with a bad menu handle, 1111h; "
                                      r"the function did nothing\n +in ERRORS\.EXE, segment 1 at [0-9A-F]{4}h\n")

    def test_the_trace_shows_calls_between_modules(self):
        machine = self.machine("modules")
        done = self.neo3x(machine, "MODULES.EXE", "--kernel-only", "--trace")
        self.assertRegex(done.stderr, r"(?m)^MODULES\.EXE, segment 1 at [0-9A-F]{4}h: LIBONE\.COUNT \(2\), "
                                      r"the last of these are its arguments:( [0-9A-F]{4})+$")
        self.assertEqual((machine / "drive_c/RESULT.TXT").read_text(encoding="cp437"),
                         programs.expected("modules", programs.ENHANCED), "the program does not notice")

    def test_the_trace_shows_calls_and_results(self):
        done = self.neo3x(self.machine("start"), "WAITS.EXE", "--kernel-only", "--trace")
        self.assertRegex(done.stderr, r"(?m)^WAITS\.EXE, segment 1 at [0-9A-F]{4}h: KERNEL\.WAITEVENT 0000\n"
                                      r" +KERNEL\.WAITEVENT: AX=[0-9A-F]{4} DX=[0-9A-F]{4}$")

    def test_the_trace_shows_calls_of_dos(self):
        done = self.neo3x(self.machine("files"), "FILES.EXE", "--kernel-only", "--trace")
        self.assertRegex(done.stderr, r"(?m)^FILES\.EXE, segment 1 at [0-9A-F]{4}h: INT 21h AX=3C[0-9A-F]{2} .* \"[^\"\n]+\"$")
        self.assertRegex(done.stderr, r"(?m)^    INT 21h: AX=[0-9A-F]{4} .*ES=[0-9A-F]{4}$")
        self.assertRegex(done.stderr, r"(?m)^    INT 21h: .* carry \(an error\)$")


if __name__ == "__main__":
    unittest.main()
