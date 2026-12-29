# SPDX-License-Identifier: GPL-2.0-or-later
"""Runs programs on the original Windows 3.1, to learn what neo3x has to do.

    w31run.py --machine DIR [--with FILE ...] PROGRAM.EXE ...

Each program is the shell of its own Windows session, in the reference VM of
the machine (docs/INSTALLER.md): Windows starts it instead of Program Manager
and ends when it ends. What it wrote to C:\\RESULT.TXT is printed. The files of
--with (libraries, other programs) and the programs are in C:\\WINDOWS. The
machine's disk is never written.

A program can ask for input: it writes a line to COM1 that begins with "@".
  @keys 1E 9E E048 E0C8    scan codes as a PC keyboard sends them: A, Up
  @mouse 5 -3              a movement to the right and up
  @buttons 1               held down from now on: 1 left, 2 right, 4 middle
  @picture NAME            the screen as NAME.ppm in the folder --pictures; then
                           Esc is pressed, so that the program goes on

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
ESCAPE = "@keys 01 81"


def shell_ini(machine, program):
    """The machine's SYSTEM.INI with another shell."""
    text = (pathlib.Path(machine) / "drive_c/WINDOWS/SYSTEM.INI").read_text(encoding="cp437")
    text, changed = re.subn(r"(?im)^shell=.*$", lambda _: f"shell={program}", text)
    if changed != 1:
        raise qemu.QemuError("no shell= line in the machine's SYSTEM.INI")
    return text


def autoexec(programs, system=None):
    """system: {program: the names of its files for C:\\WINDOWS\\SYSTEM}"""
    lines = ["@ECHO OFF", "PATH C:\\WINDOWS;", "SET TEMP=C:\\WINDOWS\\TEMP", "C:",
             "COPY A:\\FILES\\*.* C:\\WINDOWS >NUL", "MD C:\\SAVED"]
    for number, program in enumerate(programs):
        replaced = (system or {}).get(program, ())
        lines += [f"COPY A:\\INI\\{number}.INI C:\\WINDOWS\\SYSTEM.INI >NUL",
                  *(f"COPY C:\\WINDOWS\\SYSTEM\\{name} C:\\SAVED >NUL" for name in replaced),
                  *(f"COPY A:\\SYS{number}\\{name} C:\\WINDOWS\\SYSTEM >NUL" for name in replaced),
                  "CD \\WINDOWS", "WIN /S", f"ECHO == {program}>COM1",
                  f"IF EXIST {RESULT} TYPE {RESULT} >COM1", f"IF EXIST {RESULT} DEL {RESULT}",
                  *(f"COPY C:\\SAVED\\{name} C:\\WINDOWS\\SYSTEM >NUL" for name in replaced)]
    return "\n".join(lines + [f"ECHO {DONE}>COM1"]) + "\n"


def make_floppy(path, machine, programs, files, system):
    commands = autoexec([p.name.upper() for p in programs],
                        {name.upper(): [file.name.upper() for file in own] for name, own in system.items()})
    freedos.boot_floppy(path, neo3x_setup.REFERENCE_CONFIG, commands, "TESTS", log=lambda _: None)
    fat.make_dir(path, 0, "FILES")
    fat.make_dir(path, 0, "INI")
    for file in [*programs, *files]:
        fat.write_file(path, 0, f"FILES\\{file.name.upper()}", file.read_bytes())
    for number, program in enumerate(programs):
        own = system.get(program.name, ())
        if own:
            fat.make_dir(path, 0, f"SYS{number}")
        for file in own:
            fat.write_file(path, 0, f"SYS{number}\\{file.name.upper()}", file.read_bytes())
        fat.write_file(path, 0, f"INI\\{number}.INI",
                       shell_ini(machine, program.name.upper()).replace("\n", "\r\n").encode("cp437"))


def input_events(line):
    """The QMP events for a line of input that a program asks for."""
    kind, *values = line.lstrip("@").split()
    if kind == "keys":
        codes = [int(value, 16) for value in values]
        # The key's number: its code, plus 80h behind a prefix E0
        return [{"type": "key", "data": {"down": not code & 0x80, "key": {
            "type": "number", "data": code & 0x7F | (0x80 if code >> 8 == 0xE0 else 0)}}} for code in codes]
    if kind == "mouse":
        return [{"type": "rel", "data": {"axis": axis, "value": int(value)}} for axis, value in zip("xy", values, strict=True)]
    if kind == "buttons":
        held = int(values[0])
        return [{"type": "btn", "data": {"down": bool(held & bit), "button": name}}
                for bit, name in ((1, "left"), (2, "right"), (4, "middle"))]
    raise qemu.QemuError(f"a program asked for unknown input: {line}")


def serve(qmp, line, pictures):
    """Does what a program asks for."""
    if line.startswith("@picture "):
        if not pictures:
            raise qemu.QemuError(f"a program asked for \"{line}\", but no folder for pictures was given")
        picture = pathlib.Path(pictures).resolve() / f"{line.split()[1]}.ppm"
        qmp.command("screendump", filename=str(picture))
        line = ESCAPE
    events = input_events(line)
    if "keys" in line:  # one by one: the keyboard keeps only 16 bytes
        for event in events:
            qmp.command("input-send-event", events=[event])
            time.sleep(0.01)
    else:
        qmp.command("input-send-event", events=events)
        time.sleep(0.03)


def split_results(text):
    """{program: its result} from the serial port's text, without what the programs asked for."""
    results = {}
    text = re.sub(r"(?m)^@.*\r?\n", "", text)
    for part in re.split(r"(?m)^== ", text.replace("\r\n", "\n"))[1:]:
        name, _, result = part.partition("\n")
        results[name.strip()] = result.replace(DONE + "\n", "")
    return results


def run(machine, programs, files=(), timeout=60.0, system=None, pictures=None):
    """{program: the text of its RESULT.TXT}. timeout: seconds without a sign of life.
    system: {program's file name: files that replace those in C:\\WINDOWS\\SYSTEM for it}
    pictures: the folder for the pictures that programs ask for"""
    qemu.require_tools(("qemu-system-i386", "nasm", "mformat", "mcopy"))
    programs, files = [pathlib.Path(p) for p in programs], [pathlib.Path(f) for f in files]
    with tempfile.TemporaryDirectory(prefix="neo3x-w31run-") as folder:
        folder = pathlib.Path(folder)
        make_floppy(folder / "tests.img", machine, programs, files, system or {})
        vm = qemu.Machine(folder / "vm")
        disk = (pathlib.Path(machine) / "reference/disk.img").resolve()
        vm.launch([*qemu.qemu_args(run_dir=vm.run_dir, disk=disk, floppy=folder / "tests.img", boot="a",
                                   disk_snapshot=True, accel="kvm"),
                   "-debugcon", f"file:{folder / 'debug.log'}"])
        try:
            text, last, asked = "", time.monotonic(), 0
            while DONE not in text:
                time.sleep(0.2)
                # Under KVM, DOS sometimes waits for an interrupt that comes only
                # when the processor is stopped for a moment. This does so.
                with vm.qmp() as qmp:
                    qmp.hmp("info registers")
                now = vm.serial(everything=True)
                requests = re.findall(r"(?m)^(@.*?)\r?\n", now)
                for request in requests[asked:]:
                    with vm.qmp() as qmp:
                        serve(qmp, request, pictures)
                asked = len(requests)
                if now != text:
                    text, last = now, time.monotonic()
                elif time.monotonic() - last > timeout:
                    with vm.qmp() as qmp:
                        screen = qemu.screen_text(qmp, folder)[1]
                    port = (folder / "debug.log").read_text(encoding="cp437")
                    raise qemu.QemuError(f"a program did not end. So far:\n{text}\nThe screen:\n{screen}\n"
                                         f"The debug port (programs assembled with -DDEBUG_PORT):\n{port[:20000]}")
        finally:
            vm.quit()
        return split_results(text)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--machine", required=True, help="a neo3x machine folder with its reference disk")
    parser.add_argument("--with", dest="files", action="append", default=[], help="another file for C:\\WINDOWS")
    parser.add_argument("--timeout", type=float, default=60.0)
    parser.add_argument("--pictures", help="the folder for the pictures that programs ask for")
    parser.add_argument("programs", nargs="+")
    args = parser.parse_args(argv)
    try:
        for name, result in run(args.machine, args.programs, args.files, args.timeout, pictures=args.pictures).items():
            print(f"== {name}\n{result}", end="")
        return 0
    except (qemu.QemuError, fat.FatError, OSError, subprocess.SubprocessError) as error:
        print(f"w31run: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
