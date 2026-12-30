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

import w31run  # noqa: E402

PROGRAMS = ("start", "memory", "results", "local", "strings", "files", "settings", "modules", "exported", "folded", "turned", "tail", "resource", "handler", "tasks", "errors",
            "small", "faults", "ending", "timers", "clock", "keys", "input", "boot", "devices", "exceptn", "dpmi", "selves", "lookups", "blocks",
            "insides", "stacks", "notices", "catches",
            "colors", "blits", "lines", "letters", "dibs", "drive", "boxes", "ignore")
LIBRARIES = ("libone", "libtwo", "libexp", "libbad", "libmiss", "penwin")
OTHER_PROGRAMS = ("taskb", "selfload", "waits", "waitkey", "askdisp", "broken", "faulty", "misses", "damages", "unseen", "whole")
# These need the original USER and GDI and ask for pictures: only tests/vmtest_setup.py runs them.
WITH_WINDOWS = {"draws": ("shapes", "bitmaps", "text", "regions"),
                "trails": (),
                "classes": (),
                "desktop": ("progman", "menu", "groups", "calc", "control", "charmap", "winmine")}
# What a user does with the programs of Windows, as the ones above. Each picture has
# areas (left, top, right, bottom) that cannot be the same:
PALETTE = (408, 366, 610, 397)  # Paintbrush's colours that the original's 16 have to be mixed for
HIGHER_PALETTE = (398, 346, 594, 375)  # when the window is as large as the picture it opened
LOWER_PALETTE = (366, 306, 546, 331)  # when a program opens it with a picture
SELECTED_TOOL = (36, 46, 51, 53)  # its yellow is inverted, and a VGA does that in another way (docs/DRIVERS.md)
BLINKING = (348, 356, 356, 372)  # the caret that shows its speed in Control Panel,
CARET = (86, 91, 92, 107)  # and the one in a dialog after that
DRIVES = (9, 66, 326, 86)  # File Manager's: the reference VM has a drive A:,
TREE = (9, 86, 200, 440)  # and other folders on C:,
FREE_SPACE = (9, 455, 240, 475)  # and less space on it;
STATUS = (9, 455, 500, 475)  # and C:\WINDOWS holds other test files
PACKAGE = (24, 46, 64, 94)  # Object Packager's icon in Write has a red of 1, which is black on a VGA
TEMPORARY = (176, 6, 384, 22)  # the name of the file that it makes for another program is a random one
SESSIONS = {
    "writing": dict.fromkeys(("notepad", "saveas", "saved", "write", "reopened", "cardfile", "calendar", "month", "again"), ()),
    "painting": {"paint": (PALETTE,), "types": (PALETTE,), "loaded": (HIGHER_PALETTE,)},
    "games": dict.fromkeys(("clock", "digital", "sol", "turned", "dealt"), ()),
    "panel": dict.fromkeys(("color", "fonts", "ports", "mouse", "keyboard", "date", "printers", "intl", "drivers", "sound",
                            "hotdog"), ()) | {"desk": (BLINKING,), "german": (CARET,)},
    "folders": {**dict.fromkeys(("newdir", "copy"), (DRIVES, TREE, STATUS)), "copied": (DRIVES, TREE, FREE_SPACE),
                **dict.fromkeys(("details", "rename", "renamed", "delete", "sure", "deleted"), (DRIVES,)),
                **dict.fromkeys(("progman", "new", "group", "item", "made", "closed", "again", "notes"), ())},
    "packages": {**dict.fromkeys(("packager", "imported"), ()), **dict.fromkeys(("pasted", "selected", "menu", "closed"), (PACKAGE,)),
                 "opened": (PACKAGE, TEMPORARY)},
    "unpack": {"painted": (TEMPORARY, LOWER_PALETTE, SELECTED_TOOL)},
    "watson": dict.fromkeys(("watson", "choice", "fault", "clues", "after"), ()),
    "trouble": dict.fromkeys(("choice", "fault", "before", "stack", "stack2", "exit", "instruction", "division", "missing",
                              "after"), ()),
}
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
    programs = {name: make(name, "EXE") for name in PROGRAMS}
    return programs, [make(name, "DLL") for name in LIBRARIES] + [make(name, "EXE") for name in OTHER_PROGRAMS]


def system_files(program):
    """The files for C:\\WINDOWS\\SYSTEM that belong to one of the programs."""
    return sorted(program.with_name(f"{program.stem.lower()}-system").glob("*"))


def expected(name):
    return (HERE / "expected" / f"{name}.txt").read_text(encoding="cp437")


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


def answer(wish, machine):
    """The lines of an input script for what a program asks for."""
    command, _, name = wish.strip().lstrip("@").partition(" ")
    if command == "picture":  # then Esc, as from tools/w31run.py
        return [f"picture {pathlib.Path(machine).resolve() / name}.ppm\n", *answer(w31run.ESCAPE, machine)]
    return [step.strip().lstrip("@") + "\n" for step in w31run.steps(wish)]


def run(machine, program, timeout=30, options=()):
    """What a program wrote on neo3x, and what neo3x itself said. It gets the
    keys and mouse movements that it asks for (ask.inc), and the pictures of the
    screen are written to the machine's folder."""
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
                for line in answer(lines[served], machine):
                    if line.startswith("wait "):
                        time.sleep(int(line.split()[1]) / 10)
                        continue
                    process.stdin.write(line)
                    process.stdin.flush()
                    if line.startswith(("mouse", "buttons")):  # as fast as a hand
                        time.sleep(0.01)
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
