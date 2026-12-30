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
import time

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
PROGRAMS = ("start", "memory", "results", "local", "strings", "files", "settings", "modules", "resource", "handler", "tasks", "errors",
            "small", "faults", "ending", "timers", "clock", "keys", "input", "boot", "devices", "exceptn",
            "colors", "blits", "lines", "letters", "dibs", "drive")
LIBRARIES = ("libone", "libtwo", "libbad", "libmiss", "penwin")
OTHER_PROGRAMS = ("taskb", "waits", "waitkey", "askdisp", "broken")
# These need the original USER and GDI and ask for pictures: only tests/vmtest_setup.py runs them.
WITH_WINDOWS = {"draws": ("shapes", "bitmaps", "text", "regions"),
                "desktop": ("progman", "menu", "groups", "calc", "control", "charmap", "winmine")}
IN_PLACE_OF_WINDOWS = {"boot": ("gdi", "user")}  # files that replace those of Windows for this program
FONTS = {"fonts.fon": "FONTS", "oemfonts.fon": "OEMFONTS"}  # lines of SYSTEM.INI, and the modules in those files
NEO3X = pathlib.Path(os.environ.get("NEO3X_BINARY") or ROOT / "build/neo3x")


def assemble_one(folder, name, extension="EXE", of="", module=None, options=()):
    out = pathlib.Path(folder) / of / f"{(module or name).upper()}.{extension}"
    out.parent.mkdir(exist_ok=True)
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
    for name in ("GDI.EXE", "TIMER.DRV"):  # looked for, never read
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
        return f"picture {pathlib.Path(machine).resolve() / name}.ppm\nkeys 01 81\n"
    return wish.lstrip("@")


def run(machine, program, timeout=30, options=()):
    """What a program wrote on neo3x, and what neo3x itself said. It gets the
    keys and mouse movements that it asks for (ask.inc), and the pictures of the
    screen are written to the machine's folder."""
    drive_c = pathlib.Path(machine) / "drive_c"
    result, wishes = drive_c / "RESULT.TXT", drive_c / "INPUT.TXT"
    for file in (result, wishes):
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
                process.stdin.write(answer(lines[served], machine))
                process.stdin.flush()
                served += 1
            if time.monotonic() > end:
                process.kill()
            time.sleep(0.002)
        said.seek(0)
        messages = said.read()
    text = result.read_text(encoding="cp437") if result.exists() else ""
    return text, f"exit code {process.returncode}\n{messages}"
