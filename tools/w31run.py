# SPDX-License-Identifier: GPL-2.0-or-later
"""Runs programs on the original Windows 3.1, to learn what neo3x has to do.

    w31run.py --machine DIR [--with FILE ...] PROGRAM.EXE ...

Each program is the shell of its own Windows session, in the reference VM of
the machine (docs/INSTALLER.md): Windows starts it instead of Program Manager
and ends when it ends. What it wrote to C:\\RESULT.TXT is printed. The files of
--with (libraries, other programs) and the programs are in C:\\WINDOWS. The
machine's disk is never written.

A program can ask for input: it writes a line to COM1 that begins with "@".
  @type Hello, World!      the keys for this text
  @press alt-f a enter     keys and combinations, by their names
  @keys 1E 9E E048 E0C8    scan codes as a PC keyboard sends them: A, Up
  @mouse 5 -3              a movement to the right and up
  @click                   the left button, pressed and released
  @drag 100 -30            the same, with a movement in between
  @buttons 1               held down from now on: 1 left, 2 right, 4 middle
  @wait 20                 two seconds of nothing, in tenths
  @picture NAME            the screen as NAME.ppm in the folder --pictures; then
                           Esc is pressed, so that the program goes on
  @disk NAME               NAME.img from the folder --disks is in drive A: now. If
                           others may not write to the file, the disk is write-protected
  @disk none               no disk is in drive A:
  @disk back               the first one again; before the program ends, because DOS
                           goes on from there
  @cd NAME                 NAME.iso from the same folder is in the CD-ROM drive now,
                           which the PC has with --dos and --cd or --disks; or "none"

With --enhanced, Windows runs in 386 Enhanced mode, which needs --dos and MS-DOS 6.22 (dosfloppy.py): FreeDOS
cannot do it, and the DOS of Windows 98 refuses it.

The VM needs KVM (/dev/kvm): QEMU's own emulation does not check segment
limits, so programs that break them get other answers."""
import argparse
import concurrent.futures
import itertools
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "setup"), str(ROOT / "tools")]

import fat  # noqa: E402
import freedos  # noqa: E402
import media  # noqa: E402
import neo3x_setup  # noqa: E402
import qemu  # noqa: E402
import szdd  # noqa: E402

DONE = "NEO3X_RESULTS_COMPLETE"
RESULT = "C:\\RESULT.TXT"
SAID = "(said)"  # in place of a program's name: what came while it ran, such as OutputDebugString's texts
ESCAPE = "@press esc"
FLOPPY_ROOM, MS_DOS_ROOM = 1_200_000, 1_000_000  # what DOS leaves on a floppy for the programs and their files, in bytes
SETTINGS_ROOM = 4096  # of that, a program's SYSTEM.INI and the entries in the folders
# The keys of a US keyboard by QMP's names, in the order of their scan codes
KEYS = ("esc 1 2 3 4 5 6 7 8 9 0 minus equal backspace tab q w e r t y u i o p bracket_left bracket_right ret ctrl "
        "a s d f g h j k l semicolon apostrophe grave_accent shift backslash z x c v b n m comma dot slash shift_r "
        "kp_multiply alt spc caps_lock f1 f2 f3 f4 f5 f6 f7 f8 f9 f10").split()
SCAN_CODES = {name: code for code, name in enumerate(KEYS, 1)} | {
    "home": 0xE047, "up": 0xE048, "pgup": 0xE049, "left": 0xE04B, "right": 0xE04D, "end": 0xE04F, "down": 0xE050,
    "pgdn": 0xE051, "insert": 0xE052, "delete": 0xE053}


# A Sound Blaster and an Ad Lib card, with the drivers on Windows' own disks: the lines
# of SYSTEM.INI, by section, and QEMU's devices. Nobody hears them. Each has a second driver for Enhanced mode.
SOUND_DRIVERS = {"SNDBLST2.DRV": "SNDBLST2.DR_", "MSADLIB.DRV": "MSADLIB.DR_", "VSBD.386": "VSBD.38_", "VADLIBD.386": "VADLIBD.38_"}
SOUND_SETTINGS = {"drivers": "wave=sndblst2.drv\nmidi=msadlib.drv\n", "sndblst.drv": "port=220\nint=5\ndmachannel=1\n",
                  "386Enh": "device=vsbd.386\ndevice=vadlibd.386\n"}
SOUND_CARDS = ("-audiodev", "none,id=sound", "-device", "sb16,audiodev=sound,version=0x0200", "-device", "adlib,audiodev=sound")


def sound_drivers(disks, folder):
    """The drivers for `sound` of run, from the disks of Windows 3.1, in this folder."""
    with tempfile.TemporaryDirectory(prefix="neo3x-disks-") as work:
        found = media.gather([disks], work)
        for name, packed in SOUND_DRIVERS.items():
            (pathlib.Path(folder) / name).write_bytes(szdd.expand(media.find(found.root, packed).read_bytes()))
    return [pathlib.Path(folder) / name for name in SOUND_DRIVERS]


# MS-DOS in place of FreeDOS: the user's own boot disk of Windows 98, which has a CD-ROM drive, D:, or
# MS-DOS 6.22 (dosfloppy.py). Of both these files are needed; those of DOS itself are hidden and stay.
DOS_FILES = ("COMMAND.COM", "OAKCDROM.SYS", "MSCDEX.EXE")
# Windows leaves files open when a program is ended, and after 29 starts of it DOS has no room for more than the usual 30.
MS_DOS_CONFIG, CD_CONFIG = "FILES=90\nLASTDRIVE=Z\n", "DEVICE=A:\\OAKCDROM.SYS /D:NEO3XCD\n"
CD_COMMAND = "A:\\MSCDEX.EXE /D:NEO3XCD /L:D >NUL\n"


def with_settings(text, settings):
    """SYSTEM.INI with these lines at the beginning of their sections"""
    for section, lines in settings.items():
        heading = f"[{section}]\n"
        place = text.lower().find(heading.lower())
        text = text[:place + len(heading)] + lines + text[place + len(heading):] if place >= 0 else f"{text.rstrip()}\n\n{heading}{lines}"
    return text


def shell_ini(machine, program):
    """The machine's SYSTEM.INI with another shell."""
    text = (pathlib.Path(machine) / "drive_c/WINDOWS/SYSTEM.INI").read_text(encoding="cp437")
    text, changed = re.subn(r"(?im)^shell=.*$", lambda _: f"shell={program}", text)
    if changed != 1:
        raise qemu.QemuError("no shell= line in the machine's SYSTEM.INI")
    return text


def autoexec(programs, system=None, enhanced=False):
    """system: {program: the names of its files for C:\\WINDOWS\\SYSTEM}"""
    lines = ["@ECHO OFF", "PATH C:\\WINDOWS;", "SET TEMP=C:\\WINDOWS\\TEMP", "C:",
             "COPY A:\\FILES\\*.* C:\\WINDOWS >NUL", "MD C:\\SAVED"]
    for number, program in enumerate(programs):
        replaced = (system or {}).get(program, ())
        lines += [f"COPY A:\\INI\\{number}.INI C:\\WINDOWS\\SYSTEM.INI >NUL",
                  *(f"COPY C:\\WINDOWS\\SYSTEM\\{name} C:\\SAVED >NUL" for name in replaced),
                  *(f"COPY A:\\SYS{number}\\{name} C:\\WINDOWS\\SYSTEM >NUL" for name in replaced),
                  # What is said may lack the end of its line.
                  f"ECHO == {SAID}>COM1", "CD \\WINDOWS", "WIN /3" if enhanced else "WIN /S", "ECHO.>COM1", f"ECHO == {program}>COM1",
                  f"IF EXIST {RESULT} TYPE {RESULT} >COM1", f"IF EXIST {RESULT} DEL {RESULT}",
                  *(f"COPY C:\\SAVED\\{name} C:\\WINDOWS\\SYSTEM >NUL" for name in replaced)]
    return "\n".join(lines + [f"ECHO {DONE}>COM1"]) + "\n"


def ms_dos_floppy(path, dos, config, commands, with_cd):
    """A copy of the boot disk that starts with these."""
    shutil.copyfile(dos, path)
    for name in fat.mtools("mdir", "-b", "-i", path, "::/").split():
        if name.removeprefix("::/").upper() not in DOS_FILES:
            fat.mtools("mdel", "-i", path, name)
    fat.write_file(path, 0, "CONFIG.SYS", (config + MS_DOS_CONFIG + (CD_CONFIG if with_cd else "")).replace("\n", "\r\n").encode())
    fat.write_file(path, 0, "AUTOEXEC.BAT", ((CD_COMMAND if with_cd else "") + commands).replace("\n", "\r\n").encode())


def make_floppy(path, machine, programs, files, system, settings, dos=None, enhanced=False, with_cd=False):
    commands = autoexec([p.name.upper() for p in programs],
                        {name.upper(): [file.name.upper() for file in own] for name, own in system.items()}, enhanced)
    if dos:
        ms_dos_floppy(path, dos, neo3x_setup.REFERENCE_CONFIG, commands, with_cd)
    else:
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
                       with_settings(shell_ini(machine, program.name.upper()), settings).replace("\n", "\r\n").encode("cp437"))


AT_ONCE, MOST_PROGRAMS = 4, 15  # VMs, and programs in each


def floppies(programs, files, system, room=FLOPPY_ROOM):
    """The programs in groups, each of which fits on one floppy together with all the files."""
    def size(paths):
        return sum(-(-path.stat().st_size // 512) * 512 for path in paths)

    groups = []
    for program in programs:
        needed = size([program, *system.get(program.name, ())]) + SETTINGS_ROOM
        group = next((group for group in groups if group["used"] + needed <= room and len(group["programs"]) < MOST_PROGRAMS), None)
        if group is None:
            group = {"used": size(files), "programs": []}
            groups.append(group)
        group["programs"].append(program)
        group["used"] += needed
    return [group["programs"] for group in groups]


def steps(line):
    """A wish as simple ones, which only have scan codes, movements and buttons."""
    kind, _, text = line.rstrip("\r\n").partition(" ")
    if kind in ("@click", "@drag"):
        # Windows makes faster movements longer: not those of up to 4 pixels.
        x, y = map(int, text.split() or (0, 0))
        count = max(abs(x), abs(y), 1) // 4 + 1
        places = [(x * i // count, y * i // count) for i in range(count + 1)]
        moves = [f"@mouse {b[0] - a[0]} {b[1] - a[1]}" for a, b in itertools.pairwise(places)] if text else []
        return ["@buttons 1", *moves, "@buttons 0"]
    if kind not in ("@type", "@press"):
        return [line]
    codes = []
    for names in map(qemu.char_keys, text) if kind == "@type" else map(qemu.combo_keys, text.split()):
        held = [SCAN_CODES[name] for name in names]
        codes += held + [code | 0x80 for code in reversed(held)]
    return [" ".join(["@keys", *(f"{code:02X}" for code in codes)])]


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


def change_disk(qmp, name, disks, folder):
    """Another disk in drive A:. A program writes to a copy in `folder`."""
    if name == "none":
        qmp.command("eject", device="floppy0", force=True)
        return
    disk, kept = folder / "tests.img", folder / f"disk-{name}.img"
    if name != "back":
        if not disks:
            raise qemu.QemuError(f"a program asked for the disk {name}, but no folder for disks was given")
        source = pathlib.Path(disks) / f"{name}.img"
        if not kept.exists():
            shutil.copy(source, kept)
        disk = kept
    protected = name != "back" and not source.stat().st_mode & 0o200
    qmp.command("blockdev-change-medium", device="floppy0", filename=str(disk), format="raw",
                **{"read-only-mode": "read-only" if protected else "read-write"})


def change_cd(qmp, name, disks):
    """Another disc in the CD-ROM drive"""
    if name == "none":
        qmp.command("eject", device="ide1-cd0", force=True)
        return
    if not disks:
        raise qemu.QemuError(f"a program asked for the CD {name}, but no folder for disks was given")
    qmp.command("blockdev-change-medium", device="ide1-cd0", filename=str(pathlib.Path(disks) / f"{name}.iso"), format="raw")


def serve(qmp, line, pictures, folder, disks=None):
    """Does what a program asks for. A picture is written to `folder` first: QEMU
    stands still meanwhile, for seconds if it is on a disk that others use much."""
    if line.startswith("@disk "):
        change_disk(qmp, line.split()[1], disks, folder)
        return
    if line.startswith("@cd "):
        change_cd(qmp, line.split()[1], disks)
        return
    if line.startswith("@picture "):
        if not pictures:
            raise qemu.QemuError(f"a program asked for \"{line}\", but no folder for pictures was given")
        name = f"{line.split()[1]}.ppm"
        qmp.command("screendump", filename=str(folder / name))
        shutil.move(folder / name, pathlib.Path(pictures) / name)
        line = ESCAPE
    if line.startswith("@wait "):  # tenths of a second
        time.sleep(int(line.split()[1]) / 10)
        return
    for step in steps(line):
        events = input_events(step)
        if step.startswith("@keys"):  # one by one: the keyboard keeps only 16 bytes
            for event in events:
                qmp.command("input-send-event", events=[event])
                time.sleep(0.01)
        else:
            qmp.command("input-send-event", events=events)
            time.sleep(0.03)


def split_results(text):
    """{program: its result} from the serial port's text, without what the programs asked for or said."""
    results = {}
    text = re.sub(r"(?m)^@.*\r?\n", "", text)
    for part in re.split(r"(?m)^== ", text.replace("\r\n", "\n"))[1:]:
        name, _, result = part.partition("\n")
        results[name.strip()] = result.replace(DONE + "\n", "")
    results.pop(SAID, None)
    return results


def run(machine, programs, files=(), timeout=60.0, system=None, pictures=None, sound=(), disks=None, dos=None, cd=None, accel="kvm",
        enhanced=False):
    """{program: the text of its RESULT.TXT}. timeout: seconds without a sign of life.
    Programs that do not fit on one floppy, or are too many for it, run in several VMs side by side.
    system: {program's file name: files that replace those in C:\\WINDOWS\\SYSTEM for it}
    pictures: the folder for the pictures that programs ask for
    sound: the files of sound_drivers, for a PC with sound cards
    disks: the folder with the disks that programs ask for
    dos: the image of a boot disk with MS-DOS: that of Windows 98, where cd, what is in it at first, or disks
    give a CD-ROM drive too; or MS-DOS 6.22 (dosfloppy.py)
    accel: tcg for the processor that QEMU emulates: only there are errors of the coprocessor an interrupt
    enhanced: 386 Enhanced mode, which needs MS-DOS 6.22 as `dos`"""
    if enhanced and not dos:
        raise qemu.QemuError("386 Enhanced mode needs MS-DOS 6.22 (tools/dosfloppy.py)")
    qemu.require_tools(("qemu-system-i386", "nasm", "mformat", "mcopy"))
    programs, files = [pathlib.Path(p) for p in programs], [pathlib.Path(f) for f in files]
    system = {program.name: [*(system or {}).get(program.name, ()), *sound] for program in programs}
    with concurrent.futures.ThreadPoolExecutor(AT_ONCE) as pool:
        results = pool.map(lambda some: run_floppy(machine, some, files, timeout, system, pictures, sound, disks, dos, cd, accel, enhanced),
                           floppies(programs, files, system, MS_DOS_ROOM if dos else FLOPPY_ROOM))
        return {name: text for one in results for name, text in one.items()}


def run_floppy(machine, programs, files, timeout, system, pictures, sound, disks, dos, cd, accel, enhanced):
    """run, for programs that fit on one floppy"""
    with tempfile.TemporaryDirectory(prefix="neo3x-w31run-") as folder:
        folder = pathlib.Path(folder)
        make_floppy(folder / "tests.img", machine, programs, files, system, SOUND_SETTINGS if sound else {}, dos, enhanced, bool(cd or disks))
        vm = qemu.Machine(folder / "vm")
        disk = (pathlib.Path(machine) / "reference/disk.img").resolve()
        vm.launch([*qemu.qemu_args(run_dir=vm.run_dir, disk=disk, floppy=folder / "tests.img", cdrom=cd, boot="a",
                                   disk_snapshot=True, accel=accel), *(SOUND_CARDS if sound else ()),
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
                        serve(qmp, request, pictures, folder, disks)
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


def argument_parser(description):
    """What this tool and w31s3.py are called with."""
    parser = argparse.ArgumentParser(description=description, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--machine", required=True, help="a neo3x machine folder with its reference disk")
    parser.add_argument("--with", dest="files", action="append", default=[], help="another file for C:\\WINDOWS")
    parser.add_argument("--timeout", type=float, default=60.0)
    parser.add_argument("--pictures", help="the folder for the pictures that programs ask for")
    parser.add_argument("programs", nargs="+")
    return parser


def main(argv=None):
    parser = argument_parser(__doc__)
    parser.add_argument("--disks", help="the folder with the disks that programs ask for")
    parser.add_argument("--dos", help="a boot disk of Windows 98, or of dosfloppy.py: MS-DOS in place of FreeDOS")
    parser.add_argument("--cd", help="with --dos: a CD-ROM drive, and the image of the CD that is in it")
    parser.add_argument("--enhanced", action="store_true", help="386 Enhanced mode in place of Standard mode; needs --dos with MS-DOS 6.22")
    args = parser.parse_args(argv)
    try:
        for name, result in run(args.machine, args.programs, args.files, args.timeout, pictures=args.pictures, disks=args.disks,
                                dos=args.dos, cd=args.cd, enhanced=args.enhanced).items():
            print(f"== {name}\n{result}", end="")
        return 0
    except (qemu.QemuError, fat.FatError, OSError, subprocess.SubprocessError) as error:
        print(f"w31run: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
