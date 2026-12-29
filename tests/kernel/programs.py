# SPDX-License-Identifier: GPL-2.0-or-later
"""The Windows programs that test KERNEL and DOS, and what the original Windows
3.1 answered them.

Each writes what it finds to C:\\RESULT.TXT. expected/ has what it wrote on
KRNL386 in the reference VM; tests/vmtest_setup.py checks that it still does,
and test_kernel.py that neo3x gives the same."""
import os
import pathlib
import subprocess

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
PROGRAMS = ("start", "memory", "local", "strings", "files", "settings", "modules", "resource", "tasks", "errors",
            "small", "faults", "ending")
LIBRARIES = ("libone", "libtwo", "libbad", "libmiss", "penwin")
OTHER_PROGRAMS = ("taskb", "waits", "broken")
NEO3X = pathlib.Path(os.environ.get("NEO3X_BINARY") or ROOT / "build/neo3x")


def assemble(folder):
    """Makes all of them in the folder: ({name: program}, [the files they use])."""
    def make(name, extension):
        out = pathlib.Path(folder) / f"{name.upper()}.{extension}"
        subprocess.run(["nasm", "-f", "bin", "-Werror", f"-I{HERE}/", "-o", str(out), str(HERE / f"{name}.asm")],
                       check=True)
        return out

    programs = {name: make(name, "EXE") for name in PROGRAMS}
    return programs, [make(name, "DLL") for name in LIBRARIES] + [make(name, "EXE") for name in OTHER_PROGRAMS]


def expected(name):
    return (HERE / "expected" / f"{name}.txt").read_text(encoding="cp437")


def make_machine(folder, files):
    """A drive C: with no file of Windows, only what the programs look for."""
    windows = pathlib.Path(folder) / "drive_c/WINDOWS"
    (windows / "SYSTEM").mkdir(parents=True)
    (windows / "TEMP").mkdir()
    (windows / "SYSTEM/GDI.EXE").write_bytes(b"")
    (windows / "SYSTEM.INI").write_text("[boot]\n", newline="\r\n")
    (windows / "WIN.INI").write_text("[windows]\n\n[intl]\nsCountry=United States\n", newline="\r\n")
    for file in files:
        (windows / file.name).write_bytes(file.read_bytes())


def run(machine, program, timeout=30, options=()):
    """What a program wrote on neo3x, and what neo3x itself said."""
    result = pathlib.Path(machine) / "drive_c/RESULT.TXT"
    result.unlink(missing_ok=True)
    process = subprocess.run([str(NEO3X), "--machine", str(machine), "--program", f"C:\\WINDOWS\\{program.name}", *options],
                             capture_output=True, text=True, errors="replace", timeout=timeout)
    text = result.read_text(encoding="cp437") if result.exists() else ""
    return text, f"exit code {process.returncode}\n{process.stderr}"
