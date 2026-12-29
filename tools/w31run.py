# SPDX-License-Identifier: GPL-2.0-or-later
"""Runs programs on the original Windows 3.1, to learn what neo3x has to do.

    w31run.py --machine DIR [--with FILE ...] PROGRAM.EXE ...

Each program is the shell of its own Windows session, in the reference VM of
the machine (docs/INSTALLER.md): Windows starts it instead of Program Manager
and ends when it ends. What it wrote to C:\\RESULT.TXT is printed. The files of
--with (libraries, other programs) and the programs are in C:\\WINDOWS. The
machine's disk is never written.

The VM needs KVM (/dev/kvm): QEMU's own emulation does not check segment
limits, so programs that break them get other answers."""
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "setup"))

import fat  # noqa: E402
import freedos  # noqa: E402
import neo3x_setup  # noqa: E402
import qemu  # noqa: E402

DONE = "NEO3X_RESULTS_COMPLETE"
RESULT = "C:\\RESULT.TXT"


def shell_ini(machine, program):
    """The machine's SYSTEM.INI with another shell."""
    text = (pathlib.Path(machine) / "drive_c/WINDOWS/SYSTEM.INI").read_text(encoding="cp437")
    text, changed = re.subn(r"(?im)^shell=.*$", lambda _: f"shell={program}", text)
    if changed != 1:
        raise qemu.QemuError("no shell= line in the machine's SYSTEM.INI")
    return text


def autoexec(programs):
    lines = ["@ECHO OFF", "PATH C:\\WINDOWS;", "SET TEMP=C:\\WINDOWS\\TEMP", "C:",
             "COPY A:\\FILES\\*.* C:\\WINDOWS >NUL"]
    for number, program in enumerate(programs):
        lines += [f"COPY A:\\INI\\{number}.INI C:\\WINDOWS\\SYSTEM.INI >NUL",
                  "CD \\WINDOWS", "WIN /S", f"ECHO == {program}>COM1",
                  f"IF EXIST {RESULT} TYPE {RESULT} >COM1", f"IF EXIST {RESULT} DEL {RESULT}"]
    return "\n".join(lines + [f"ECHO {DONE}>COM1"]) + "\n"


def make_floppy(path, machine, programs, files):
    freedos.boot_floppy(path, neo3x_setup.REFERENCE_CONFIG, autoexec([p.name.upper() for p in programs]), "TESTS",
                        log=lambda _: None)
    fat.make_dir(path, 0, "FILES")
    fat.make_dir(path, 0, "INI")
    for file in [*programs, *files]:
        fat.write_file(path, 0, f"FILES\\{file.name.upper()}", file.read_bytes())
    for number, program in enumerate(programs):
        fat.write_file(path, 0, f"INI\\{number}.INI",
                       shell_ini(machine, program.name.upper()).replace("\n", "\r\n").encode("cp437"))


def split_results(text):
    """{program: its result} from the serial port's text."""
    results = {}
    for part in re.split(r"(?m)^== ", text.replace("\r\n", "\n"))[1:]:
        name, _, result = part.partition("\n")
        results[name.strip()] = result.replace(DONE + "\n", "")
    return results


def run(machine, programs, files=(), timeout=60.0):
    """{program: the text of its RESULT.TXT}. timeout: seconds without a sign of life."""
    qemu.require_tools(("qemu-system-i386", "nasm", "mformat", "mcopy"))
    programs, files = [pathlib.Path(p) for p in programs], [pathlib.Path(f) for f in files]
    with tempfile.TemporaryDirectory(prefix="neo3x-w31run-") as folder:
        folder = pathlib.Path(folder)
        make_floppy(folder / "tests.img", machine, programs, files)
        vm = qemu.Machine(folder / "vm")
        disk = (pathlib.Path(machine) / "reference/disk.img").resolve()
        vm.launch(qemu.qemu_args(run_dir=vm.run_dir, disk=disk, floppy=folder / "tests.img", boot="a",
                                 disk_snapshot=True, accel="kvm"))
        try:
            text, last = "", time.monotonic()
            while DONE not in text:
                time.sleep(0.2)
                # Under KVM, DOS sometimes waits for an interrupt that comes only
                # when the processor is stopped for a moment. This does so.
                with vm.qmp() as qmp:
                    qmp.hmp("info registers")
                now = vm.serial(everything=True)
                if now != text:
                    text, last = now, time.monotonic()
                elif time.monotonic() - last > timeout:
                    with vm.qmp() as qmp:
                        screen = qemu.screen_text(qmp, folder)[1]
                    raise qemu.QemuError(f"a program did not end. So far:\n{text}\nThe screen:\n{screen}")
        finally:
            vm.quit()
        return split_results(text)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--machine", required=True, help="a neo3x machine folder with its reference disk")
    parser.add_argument("--with", dest="files", action="append", default=[], help="another file for C:\\WINDOWS")
    parser.add_argument("--timeout", type=float, default=60.0)
    parser.add_argument("programs", nargs="+")
    args = parser.parse_args(argv)
    try:
        for name, result in run(args.machine, args.programs, args.files, args.timeout).items():
            print(f"== {name}\n{result}", end="")
        return 0
    except (qemu.QemuError, fat.FatError, OSError, subprocess.SubprocessError) as error:
        print(f"w31run: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
