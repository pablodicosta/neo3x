# SPDX-License-Identifier: GPL-2.0-or-later
"""The Windows programs that test KERNEL and DOS, and what the original Windows
3.1 answered them.

Each writes what it finds to C:\\RESULT.TXT. expected/ has what it wrote on
KRNL386 in the reference VM; tests/vmtest_setup.py checks that it still does,
and test_kernel.py that neo3x gives the same."""
import functools
import os
import pathlib
import subprocess
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import disks  # noqa: E402
import w31run  # noqa: E402
import webserver  # noqa: E402

# None may be called NOTHERE: several look for a program of that name, which has to be missing.
PROGRAMS = ("start", "stacked", "apart", "memory", "results", "local", "heaps", "strings", "files", "settings", "modules", "layers", "exported", "folded", "turned", "tail", "resource", "large", "named", "handler", "tasks", "errors",
            "small", "ports", "notdos", "reads", "dosbusy", "diskkind", "shares", "whatmode", "faults", "ending", "timers", "keys", "input", "boot", "devices", "exceptn", "dpmi", "selves", "lookups", "blocks",
            "insides", "toolsize", "stacks", "notices", "catches", "leaves", "owners",
            "colors", "blits", "lines", "letters", "dibs", "drive", "boxes", "ignore")
LIBRARIES = ("libone", "libtwo", "libbase", "libmid", "libtop", "libsick", "libexp", "libbad", "libmiss", "penwin")
OTHER_PROGRAMS = ("holder", "user1", "user2", "taskb", "selfload", "waits", "waitkey", "askdisp", "broken", "faulty", "misses", "several", "damages", "unseen", "whole")
# In 386 Enhanced mode the files are expected/NAME.386.txt, where there is one: then the original answers in another way
# than in Standard mode. A ? there is for what belongs to one PC or moment.
ENHANCED, STANDARD = ".386", ("--standard",)
ONLY_ENHANCED = ("host386", "mem386")
# In this mode the original runs on MS-DOS 6.22, which the lines with these numbers show; it is no matter of the mode.
ON_MS_DOS = {"start": {38: "program path=C:\\WINDOWS\\system\\KRNL386.EXE"},
             "files": {28: "information=0002", 145: "DeletePathname=0002", 180: "set the same code page error=0001"},
             "notdos": {4: "    carry=0000", 8: "    carry=0000"},  # where MS-DOS 7.1 is as FreeDOS
             "tasks": {24: "environment=PROMPT=$P$G"}}
# Those that call the display driver, on a screen with 256 colours. The originals are a
# driver of S3 (expected/NAME.256.txt) and the VGA's (expected/NAME.txt): each line has to be
# as from one of them, but for these numbers of lines (docs/DRIVERS.md, "256 colours"):
WITH_256_COLORS = {"mixed": (), "blits": (), "lines": (), "letters": (),
                   "colors": (267, 270, 279)}  # hatches begin where S3's do, and have the colours of the VGA's
# These need the original USER and GDI and ask for pictures: only tests/vmtest_setup.py runs them.
WITH_WINDOWS = {"draws": ("shapes", "bitmaps", "text", "regions"),
                "trails": (),
                "classes": (),
                "scaled": (),
                "desktop": ("progman", "menu", "groups", "calc", "control", "charmap", "winmine")}
# The same with 256 colours: pictures, the numbers of lines that S3's driver gets wrong,
# and the areas of pictures that it does: it cannot put a bitmap of 24 bits on this screen.
WITH_WINDOWS_256 = {"draws": (("shapes", "bitmaps", "text", "regions"), (), ()),
                    "palette": (("before", "animated"), (), ()),
                    "bits": (("bits",), (48, 106), ((10, 200, 330, 280),))}
# What a user does with the programs of Windows, as the ones above. Each picture has
# areas (left, top, right, bottom) that cannot be the same:
PALETTE = (408, 366, 610, 397)  # Paintbrush's colours that the original's 16 have to be mixed for
HIGHER_PALETTE = (398, 346, 594, 375)  # when the window is as large as the picture it opened
LOWER_PALETTE = (366, 306, 546, 331)  # when a program opens it with a picture
SELECTED_TOOL = (36, 46, 51, 53)  # its yellow is inverted, and a VGA does that in another way (docs/DRIVERS.md)
BLINKING = (348, 356, 356, 372)  # the caret that shows its speed in Control Panel,
CARET = (86, 91, 92, 107)  # and the one in a dialog after that
TREE = (9, 86, 200, 440)  # File Manager's: the reference VM has other folders on C:,
FREE_SPACE = (9, 455, 240, 475)  # and less space on it;
STATUS = (9, 455, 500, 475)  # and C:\WINDOWS holds other test files
PACKAGE = (24, 46, 64, 94)  # Object Packager's icon in Write has a red of 1, which is black on a VGA
SECONDS = (576, 410, 586, 423)  # since the first click in Solitaire: 0 or 1, as busy as the computer is
TEMPORARY = (176, 6, 384, 22)  # the name of the file that it makes for another program is a random one
RECORD_BUTTON = (271, 143, 286, 158)  # the original's card cannot record as finely as the file is
DRIVER_LIST = (42, 92, 228, 181)  # Control Panel names the card's two drivers, which neo3x does not have;
SAME_DRIVERS, SAME_ON_ORIGINAL = (42, 104, 304, 156), (42, 130, 304, 182)  # those after them, but for the selected one, are the same
SESSIONS = {
    "sounding": {**dict.fromkeys(("recorder", "played"), (RECORD_BUTTON,)), **dict.fromkeys(("player", "ended", "tune", "devices"), ())},
    "writing": dict.fromkeys(("notepad", "saveas", "saved", "write", "reopened", "cardfile", "calendar", "month", "again"), ()),
    "painting": {"paint": (PALETTE,), "types": (PALETTE,), "loaded": (HIGHER_PALETTE,)},
    "games": {**dict.fromkeys(("clock", "digital", "sol", "dealt"), ()), "turned": (SECONDS,)},
    "panel": dict.fromkeys(("color", "fonts", "ports", "mouse", "keyboard", "date", "printers", "intl", "drivers", "sound",
                            "hotdog"), ()) | {"desk": (BLINKING,), "german": (CARET,), "printers": (DRIVER_LIST,)},
    "folders": {**dict.fromkeys(("newdir", "copy"), (TREE, STATUS)), "copied": (TREE, FREE_SPACE),
                **dict.fromkeys(("details", "rename", "renamed", "delete", "sure", "deleted", "progman", "new", "group", "item", "made", "closed", "again", "notes"), ())},
    "packages": {**dict.fromkeys(("packager", "imported"), ()), **dict.fromkeys(("pasted", "selected", "menu", "closed"), (PACKAGE,)),
                 "opened": (PACKAGE, TEMPORARY)},
    "unpack": {"painted": (TEMPORARY, LOWER_PALETTE, SELECTED_TOOL)},
    "watson": dict.fromkeys(("watson", "choice", "fault", "clues", "after"), ()),
    "trouble": dict.fromkeys(("choice", "fault", "before", "stack", "stack2", "exit", "instruction", "division", "missing",
                              "after"), ()),
}
# Those that ask for disks (disks). The original has MS-DOS and a CD-ROM drive for them, from the user's boot disk
# of Windows 98 (tools/w31run.py, dos=); expected/ has what it wrote.
WITH_DISKS = ("floppies", "cds")
# These, and the session diskwork, write to their floppies. The original does it in Enhanced mode, on MS-DOS 6.22.
WRITES_TO_DISKS = ("writes", "tracks")
DISK_SESSIONS = {"nodisk": ("cdfree", "cdopen", "open", "dos", "exists", "exec", "missing", "create"),
                 "diskbar": ("floppy", "folder", "cd", "cddetails", "changed"),
                 "diskwork": ("label", "labelled", "format", "sure", "formatted", "empty", "diskcopy")}
CD = "cd"  # the one that is in the drive at first
# A CD with music: expected/albums.txt is from the original with the CD-ROM drive of DOSBox-X, which cannot go on after a pause
# (51 and 53) and does not say where it is after "seek" (66 and 67): there neo3x does as Microsoft's description of MCI says.
MUSIC_CD, MUSIC_SECONDS = "music", (5, 4, 3)
# Errors of the coprocessor: the original needs the processor that QEMU emulates (w31run.run, accel="tcg"). That one
# differs from a real one in the lines that WITH_COPROCESSOR names: a bit of the control word that is always 1, and
# more numbers than fit into the coprocessor, which WIN87EM.DLL is there for. expected/ has what a real one gives.
WITH_COPROCESSOR = {"latch": {}, "numbers": {2: "the hardware has=133C", 9: "    their sum=0038"}}
# With WINSOCK.DLL, which the original does not have: expected/ is right by the specification of Windows Sockets 1.1
# (docs/WINSOCK.md). postbox.asm stands in for USER in the second one.
WITH_NETWORK = ("sockets", "posts")
WITH_SOUND_CARDS = ("sounding", "panel", "desktop")  # the original has some for these: without one, Control Panel has less to show
# Those that use MMSYSTEM. For the first ones the original has sound cards (w31run.sound_drivers); QEMU's has no
# microphone, so nothing is ever recorded there. The original has no driver for a joystick, and none that can
# change its volume: expected/ has what Microsoft's description of such drivers says.
WITH_SOUND = ("waves", "tunes", "records", "tells")
WITHOUT_ORIGINAL = ("sticks", "volumes")
SOUND_LIBRARY = "libtold"
# What a session logs with 256 colours in place of what it does on a VGA, by the number of the line: a file
# with 16 colours has the light grey before the dark one then, as with S3's driver (program bits).
SESSION_LINES_256 = {"painting": {4: " =000000808000800000008000800080800000C0C0C000808080000000FF0000FF", 19: " sum=3B4C"}}
SESSION_FILES = {"trouble": ("faulty", "misses"), "watson": ("faulty",)}  # other programs that a session starts
USER_AND_GDI = ("gdi", "user")
IN_PLACE_OF_WINDOWS = dict.fromkeys(("boot", "boxes", "ignore"), USER_AND_GDI)  # files that replace those of Windows for this program
FONTS = {"fonts.fon": "FONTS", "oemfonts.fon": "OEMFONTS"}  # lines of SYSTEM.INI, and the modules in those files
NEO3X = pathlib.Path(os.environ.get("NEO3X_BINARY") or ROOT / "build/neo3x")


def assemble_one(folder, name, extension="EXE", of="", module=None, options=()):
    out = pathlib.Path(folder) / of / f"{(module or name).upper()}.{extension}"
    out.parent.mkdir(parents=True, exist_ok=True)
    more = [f"-DMODULE='{module}'"] if module else []
    subprocess.run(["nasm", "-f", "bin", "-Werror", *options, *more, f"-I{HERE}/", "-o", str(out),
                    str(HERE / f"{name}.asm")], check=True)
    return out


def assemble(folder, *options):
    """Makes those of PROGRAMS in the folder: ({name: program}, [the files they use]).
    options: for nasm, such as "-DDEBUG_PORT" (log.inc)."""
    make = functools.partial(assemble_one, folder, options=options)
    for program, names in IN_PLACE_OF_WINDOWS.items():
        for name in names:
            make(name, "EXE", of=f"{program}-system")
    for module in FONTS.values():
        make("font", "FON", of="fonts", module=module)
    programs = {name: make(name, "EXE") for name in (*PROGRAMS, *ONLY_ENHANCED)}
    return programs, [make(name, "DLL") for name in LIBRARIES] + [make(name, "EXE") for name in OTHER_PROGRAMS]


def assemble_with_postbox(folder, name, *options):
    """A program for which postbox.asm stands in for USER and GDI"""
    for module in ("USER", "GDI"):
        assemble_one(folder, "postbox", of=f"{name}-system", module=module)
    for module in FONTS.values():
        assemble_one(folder, "font", "FON", of="fonts", module=module)
    return assemble_one(folder, name, options=options)


def assemble_fetch(assemble_it, port, page, *options):
    """fetch.asm for a file of webserver.py; and what it has to log of it, both times that it gets it"""
    program = assemble_it("-DHOST='localhost'", f"-DPORT={port}", "-DFILE='/page'", *options)
    answer = webserver.head(page) + page
    return program, [f"received={len(answer):08X}", f"    sum={sum(answer) & 0xFFFF:04X}"] * 2


def make_disks(folder):
    """The images that the programs ask for by their names, and the CD with music."""
    folder = pathlib.Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    disks.floppy(folder / "first.img", "FIRST", {"HELLO.TXT": b"Hello from the first disk", "SUB\\DEEP.TXT": b"deep"})
    disks.floppy(folder / "second.img", "SECOND", {"OTHER.TXT": b"Hello from the second disk", "HELLO.TXT": b"second"})
    disks.floppy(folder / "locked.img", "LOCKED", {"HELLO.TXT": b"Hello from the locked disk"}, protected=True)
    disks.floppy(folder / "work.img", "WORK", {"HELLO.TXT": b"Hello from the disk to write to", "SUB\\DEEP.TXT": b"deep"})
    disks.floppy(folder / "small.img", "SMALL", {}, kilobytes=720)
    (folder / f"{CD}.iso").write_bytes(disks.iso("NEO3X_TEST_CD", {
        "HELLO.TXT": b"Hello from the CD", "SUB\\DEEP.TXT": b"deep", "SUB\\MORE\\LONG.BIN": bytes(range(256)) * 20}))
    disks.mixed_cd(folder / f"{MUSIC_CD}.cue", "MUSIC", {"HELLO.TXT": b"Hello from the CD"}, MUSIC_SECONDS)
    return folder


def system_files(program):
    """The files for C:\\WINDOWS\\SYSTEM that belong to one of the programs."""
    return sorted(program.with_name(f"{program.stem.lower()}-system").glob("*"))


def expected(name, kind=""):
    """kind: .256 for a screen with 256 colours, .386 (ENHANCED) for 386 Enhanced mode"""
    path = HERE / "expected" / f"{name}{kind}.txt"
    if kind == ENHANCED and not path.exists():
        path = HERE / "expected" / f"{name}.txt"
    return path.read_text(encoding="cp437")


def expected_enhanced(name, written):
    """Both as lines; where the expected ones have a ?, the others have it too."""
    lines, found = expected(name, ENHANCED).splitlines(), written.splitlines()
    if (HERE / "expected" / f"{name}{ENHANCED}.txt").exists():
        for i, (line, other) in enumerate(zip(lines, found, strict=False)):
            if len(line) == len(other):
                found[i] = "".join("?" if wanted == "?" else has for wanted, has in zip(line, other, strict=True))
    return lines, found


def make_machine(folder, program, files):
    """A drive C: with no file of Windows, only the program and what it looks for."""
    system = [*system_files(program), *program.parent.glob("fonts/*")]
    windows = pathlib.Path(folder) / "drive_c/WINDOWS"
    (windows / "SYSTEM").mkdir(parents=True)
    (windows / "TEMP").mkdir()
    for name in ("GDI.EXE", "TIMER.DRV", "TOOLHELP.DLL"):  # looked for, never read
        (windows / "SYSTEM" / name).write_bytes(b"")
    boot = "".join(f"{key}={module.lower()}.fon\n" for key, module in FONTS.items())
    (windows / "SYSTEM.INI").write_text(f"[boot]\n{boot}", newline="\r\n")
    (windows / "WIN.INI").write_text("[windows]\n\n[intl]\nsCountry=United States\n", newline="\r\n")
    for file, place in [*((file, windows) for file in [program, *files]), *((file, windows / "SYSTEM") for file in system)]:
        (place / file.name).write_bytes(file.read_bytes())


def answer(wish, machine, images=None):
    """The lines of an input script for what a program asks for."""
    command, _, name = wish.strip().lstrip("@").partition(" ")
    if command in ("disk", "cd"):
        if name in ("none", "back"):
            return [f"eject {'A' if command == 'disk' else 'D'}\n"]
        return [f"disk {pathlib.Path(images).resolve() / name}{'.img' if command == 'disk' else '.iso'}\n"]
    if command == "picture":  # then Esc, as from tools/w31run.py
        return [f"picture {pathlib.Path(machine).resolve() / name}.ppm\n", *answer(w31run.ESCAPE, machine)]
    return [step.strip().lstrip("@") + "\n" for step in w31run.steps(wish)]


def run(machine, program, timeout=30, options=(), images=None):
    """What a program wrote on neo3x, and what neo3x itself said. It gets the
    keys and mouse movements that it asks for (ask.inc), and the disks from the
    folder `images`; the pictures of the screen are written to the machine's folder."""
    drive_c = pathlib.Path(machine) / "drive_c"
    result, wishes, answers = (drive_c / name for name in ("RESULT.TXT", "INPUT.TXT", "SERVED.TXT"))
    for file in (result, wishes, answers):
        file.unlink(missing_ok=True)
    if not (drive_c / "WINDOWS/SYSTEM/USER.EXE").exists():
        options = ("--kernel-only", *options)
    options = ("--headless", *options)
    end = time.monotonic() + timeout
    with open(pathlib.Path(machine) / "stderr.txt", "w+", errors="replace") as said, subprocess.Popen(
            [str(NEO3X), "--machine", str(machine), "--program", f"C:\\WINDOWS\\{program.name}", "--input-script", "-",
             *options], stdin=subprocess.PIPE, stdout=said, stderr=said, text=True) as process:
        served = 0
        while process.poll() is None:
            lines = wishes.read_text().splitlines(keepends=True) if wishes.exists() else []
            while served < len(lines) and lines[served].endswith("\n"):
                for line in answer(lines[served], machine, images):
                    if line.startswith("wait "):
                        time.sleep(int(line.split()[1]) / 10)
                        continue
                    process.stdin.write(line)
                    process.stdin.flush()
                    if line.startswith(("mouse", "buttons")):  # as fast as a hand
                        time.sleep(0.01)
                    if line.startswith(("disk", "eject")):  # the program is told when it is in
                        time.sleep(0.2)
                served += 1
                with answers.open("ab") as file:  # a session waits for it (ask.inc)
                    file.write(b".")
            if time.monotonic() > end:
                process.kill()
            time.sleep(0.002)
        said.seek(0)
        messages = said.read()
    text = result.read_text(encoding="cp437") if result.exists() else ""
    return text, f"exit code {process.returncode}\n{messages}"
