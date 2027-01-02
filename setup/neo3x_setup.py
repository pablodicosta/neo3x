# SPDX-License-Identifier: GPL-2.0-or-later
"""neo3x-setup: makes a neo3x machine from the user's Windows 3.1 media.

    neo3x_setup.py [--machine DIR] [--user NAME] MEDIA...

MEDIA: floppy images, a folder holding them, a folder with the disks'
contents, or an installed WINDOWS folder. From disks, Windows Setup runs
unattended (SETUP /H) on FreeDOS in a QEMU without a display.

The machine folder gets:
    drive_c/WINDOWS     Windows 3.1, as Setup installed it: neo3x's C:
    drive_c/AUTOEXEC.BAT, CONFIG.SYS, DOS/SHARE.EXE
                        as a PC has them, for setup programs
    reference/disk.img  the same installation on a FAT16 disk: the reference VM
    reference/boot.img  a FreeDOS floppy that starts it with WIN /S
    machine.json, setup.log
"""
import argparse
import datetime
import json
import os
import pathlib
import re
import shutil
import struct
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import fat
import freedos
import media
import qemu
import shh
import szdd
import toolkit

VERSION = "0.0.1"
SETUP_DIR = "W31SETUP"
CD_AUDIO = "MCICDA.DRV"
COMPLETE = "NEO3X_SETUP_COMPLETE"

SETUP_CONFIG = "FILES=40\nBUFFERS=20\n"
SETUP_AUTOEXEC = f"""@ECHO OFF
ECHO NEO3X_DOS_READY>COM1
C:
CD \\{SETUP_DIR}
SETUP /H:C:\\{SETUP_DIR}\\NEO3X.SHH
ECHO {COMPLETE}>COM1
"""
# What Setup proposed in CONFIG.WIN and AUTOEXEC.WIN, without SMARTDRV (a
# write cache would lose data when a VM is stopped).
REFERENCE_CONFIG = "FILES=30\nBUFFERS=30\nDEVICE=C:\\WINDOWS\\HIMEM.SYS\nSTACKS=9,256\n"
REFERENCE_AUTOEXEC = """@ECHO OFF
PATH C:\\WINDOWS;
SET TEMP=C:\\WINDOWS\\TEMP
C:
CD \\WINDOWS
ECHO NEO3X_WINDOWS_START>COM1
WIN /S
ECHO NEO3X_WINDOWS_EXIT>COM1
"""

# What every PC with Windows has on C:. Setup programs add lines to them; neo3x reads PATH and SET in the first one.
START_FILES = {
    "AUTOEXEC.BAT": "@ECHO OFF\nPROMPT $P$G\nPATH C:\\WINDOWS;C:\\DOS\nSET TEMP=C:\\WINDOWS\\TEMP\n",
    "CONFIG.SYS": "FILES=40\nBUFFERS=30\nDEVICE=C:\\WINDOWS\\HIMEM.SYS\n",
}
# Setup programs that want SHARE look for this file, and add it to AUTOEXEC.BAT. What it is for is in neo3x's own DOS.
# This one only says so, should DOS ever start it.
SHARE, SHARE_SAYS = "DOS/SHARE.EXE", b"SHARE is a part of neo3x's own DOS.\r\n$"

# Questions Setup asks even in unattended mode, as OCR reads them, and the
# answers. Setup looks for MS-DOS system files on the boot floppy, which
# holds FreeDOS: Cancel puts its files in C:\WINDOWS instead.
DIALOGS = (
    (re.compile(r"cannot\s+(find\s+or\s+cannot\s+)?update\s+your\s+system", re.I), "esc",
     "Setup found no MS-DOS system files on the boot floppy: Cancel, files go to C:\\WINDOWS"),
    (re.compile(r"has\s+been\s+saved\s+as", re.I), "ret",
     "Setup saved its CONFIG.SYS and AUTOEXEC.BAT changes as C:\\WINDOWS\\*.WIN: OK"),
)
FAILURES = re.compile(r"general\s+protection|application\s+error|setup\s+cannot\s+continue|"
                      r"not\s+enough\s+(memory|disk)|insufficient\s+(memory|disk)|bad\s+command|file\s+not\s+found",
                      re.I)
REQUIRED = ("WIN.COM", "WIN.INI", "SYSTEM.INI", "PROGMAN.EXE", "PROGMAN.INI", "WINFILE.EXE", "HIMEM.SYS",
            "SYSTEM/KRNL386.EXE", "SYSTEM/USER.EXE", "SYSTEM/GDI.EXE", "SYSTEM/DOSX.EXE", "SYSTEM/VGA.DRV",
            "SYSTEM/KEYBOARD.DRV", "SYSTEM/MOUSE.DRV", "SYSTEM/SYSTEM.DRV")


class SetupError(RuntimeError):
    pass


def default_machine():
    data = pathlib.Path(os.environ.get("XDG_DATA_HOME") or pathlib.Path.home() / ".local" / "share")
    return data / "neo3x" / "machines" / "win31"


def answer_for(screen):
    """(keys, note) for a known Setup question on the screen, else None."""
    for pattern, keys, note in DIALOGS:
        if pattern.search(screen):
            return keys, note
    return None


def missing_files(windows):
    return [name for name in REQUIRED if media.find(windows, name) is None]


class Log:
    def __init__(self, path, quiet=False):
        self.path, self.quiet, self.start = path, quiet, time.monotonic()

    def __call__(self, message):
        line = f"{time.monotonic() - self.start:6.0f}s  {message}"
        with open(self.path, "a", encoding="utf-8") as log:
            log.write(line + "\n")
        if not self.quiet:
            print(line, flush=True)


def run_setup(run_dir, disk, floppy, log, timeout=1200.0, poll=2.0):
    """Boots the setup floppy and follows Setup until it reports completion."""
    machine = qemu.Machine(run_dir)
    machine.launch(qemu.qemu_args(run_dir=run_dir, disk=disk, floppy=floppy, boot="a"))
    try:
        deadline = time.monotonic() + timeout
        phase, answered, text = None, None, ""
        while time.monotonic() < deadline:
            serial = machine.serial(everything=True)
            if COMPLETE in serial:
                log("Setup finished")
                return
            with machine.qmp() as monitor:
                kind, text = qemu.screen_text(monitor, run_dir)
                now = "DOS part" if kind == "text" else "Windows part"
                if "NEO3X_DOS_READY" in serial and now != phase:
                    phase = now
                    log(f"Setup, {phase}")
                answer = answer_for(text)
                if answer and answer != answered:
                    log(answer[1])
                    qemu.send_keys(monitor, answer[0])
                answered = answer
            failure = FAILURES.search(text)
            if failure:
                raise SetupError(f"Setup failed ({failure.group(0)}); the screen:\n{text.rstrip()}")
            time.sleep(poll)
        raise SetupError(f"Setup did not finish within {timeout:.0f} s; the screen:\n{text.rstrip()}")
    finally:
        machine.quit()


def check_boot(run_dir, disk, floppy, log, timeout=180.0):
    """Starts Windows from the reference disk (left unchanged) until Program Manager shows."""
    machine = qemu.Machine(run_dir)
    machine.launch(qemu.qemu_args(run_dir=run_dir, disk=disk, floppy=floppy, boot="a", disk_snapshot=True))
    try:
        deadline, text = time.monotonic() + timeout, ""
        while time.monotonic() < deadline:
            with machine.qmp() as monitor:
                _, text = qemu.screen_text(monitor, run_dir)
            if re.search(r"program\s+manager", text, re.I):
                log("Windows starts: Program Manager is on the screen")
                return
            time.sleep(2)
        raise SetupError(f"Windows did not reach Program Manager within {timeout:.0f} s; the screen:\n{text.rstrip()}")
    finally:
        machine.quit()


def share_program():
    """A program of DOS that prints SHARE_SAYS"""
    header_size, stack_size = 32, 256
    code = bytes((0x0E, 0x1F, 0xBA, 0x0E, 0x00, 0xB4, 0x09, 0xCD, 0x21, 0xB8, 0x00, 0x4C, 0xCD, 0x21)) + SHARE_SAYS  # the text is at 0Eh
    size = header_size + len(code)
    header = struct.pack("<2s13H", b"MZ", size % 512, size // 512 + 1, 0, header_size // 16, stack_size // 16, 0xFFFF,
                         (len(code) + 15) // 16, stack_size, 0, 0, 0, header_size - 4, 0)
    return header.ljust(header_size, b"\0") + code


def make_dos_files(drive_c):
    """What is not there yet"""
    for name, text in START_FILES.items():
        if not (drive_c / name).exists():
            (drive_c / name).write_text(text, newline="\r\n")
    if not (drive_c / SHARE).exists():
        (drive_c / SHARE).parent.mkdir(exist_ok=True)
        (drive_c / SHARE).write_bytes(share_program())


def add_cd_audio(disk, offset, disks):
    """The driver for audio CDs, which Setup names in SYSTEM.INI but leaves on the disks
    until the user installs it with Control Panel."""
    packed = media.find(disks, f"{CD_AUDIO[:-1]}_")
    if packed:
        fat.write_file(disk, offset, f"WINDOWS/SYSTEM/{CD_AUDIO}", szdd.expand(packed.read_bytes()))


def install(paths, machine_dir, user="neo3x", timeout=1200.0, boot_check=True, keep_work=False, quiet=False,
            freedos_source=None):
    """freedos_source: a mirror's base URL or a local folder with the FreeDOS
    packages (default $NEO3X_FREEDOS_SOURCE, else the pinned URLs)."""
    freedos_source = freedos_source or os.environ.get("NEO3X_FREEDOS_SOURCE") or None
    machine_dir = pathlib.Path(machine_dir)
    if machine_dir.exists() and any(p.name != "setup.log" for p in machine_dir.iterdir()):
        raise SetupError(f"{machine_dir} exists and is not empty; choose another --machine folder")
    for tool in ("mformat", "mcopy", "nasm"):
        if shutil.which(tool) is None:
            raise SetupError(f"{tool} is missing; install mtools and nasm")
    qemu.require_tools()
    machine_dir.mkdir(parents=True, exist_ok=True)
    work = machine_dir / ".setup-work"
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir()
    log = Log(machine_dir / "setup.log", quiet)
    try:
        found = media.gather(paths, work)
        log(f"media: {found.description}, Windows {found.version}")
        disk = work / "disk.img"
        offset = fat.create_hard_disk(disk)
        if found.kind == "disks":
            fat.make_dir(disk, offset, SETUP_DIR)
            fat.copy_in(disk, offset, sorted(found.root.iterdir()), SETUP_DIR)
            fat.write_file(disk, offset, f"{SETUP_DIR}/NEO3X.SHH", shh.setup_shh(user).encode("ascii"))
            floppy = work / "setup-boot.img"
            freedos.boot_floppy(floppy, SETUP_CONFIG, SETUP_AUTOEXEC, "NEO3XSETUP", freedos_source, log=log)
            log("running Windows Setup on FreeDOS")
            run_setup(work / "setup-run", disk, floppy, log, timeout)
            add_cd_audio(disk, offset, found.root)
        else:
            fat.make_dir(disk, offset, "WINDOWS")
            fat.copy_in(disk, offset, sorted(found.root.iterdir()), "WINDOWS")
            log("copied the installed Windows folder")
        fat.copy_out(disk, offset, "WINDOWS", machine_dir / "drive_c")
        windows = machine_dir / "drive_c" / "WINDOWS"
        missing = missing_files(windows)
        if missing:
            raise SetupError(f"the installation lacks {', '.join(missing)}")
        make_dos_files(machine_dir / "drive_c")
        reference = machine_dir / "reference"
        reference.mkdir()
        shutil.move(disk, reference / "disk.img")
        freedos.boot_floppy(reference / "boot.img", REFERENCE_CONFIG, REFERENCE_AUTOEXEC, "NEO3XREF", freedos_source,
                            log=log)
        if boot_check:
            check_boot(work / "boot-run", reference / "disk.img", reference / "boot.img", log)
        (machine_dir / "machine.json").write_text(json.dumps({
            "neo3x_setup": VERSION,
            "windows": found.version,
            "media": found.description,
            "created": datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds"),
            "drive_c": "drive_c",
            "reference": {"disk": "reference/disk.img", "partition_offset": offset, "boot_floppy": "reference/boot.img"},
            "toolkit": {name: entry["sha256"] for name, entry in toolkit.ENTRIES.items()},
            "freedos_source": freedos_source or "pinned URLs",
        }, indent=2) + "\n")
        log(f"machine ready: {machine_dir}")
    except BaseException as error:
        log(f"failed: {error}")
        for name in ("drive_c", "reference", "machine.json"):
            target = machine_dir / name
            shutil.rmtree(target, ignore_errors=True) if target.is_dir() else target.unlink(missing_ok=True)
        raise
    finally:
        if not keep_work:
            shutil.rmtree(work, ignore_errors=True)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("media", nargs="+", help="floppy images, or one folder")
    parser.add_argument("--machine", default=str(default_machine()), help="machine folder (default %(default)s)")
    parser.add_argument("--user", default="neo3x", help="the user name Setup registers (default %(default)s)")
    parser.add_argument("--timeout", type=float, default=1200, help="seconds Setup may take (default %(default)s)")
    parser.add_argument("--freedos-source", metavar="URL_OR_DIR",
                        help="where to get FreeDOS (kernel.zip, freecom.zip): a mirror's base URL or a local folder; "
                             "default $NEO3X_FREEDOS_SOURCE, else "
                             f"{toolkit.default_source(toolkit.ENTRIES['freedos-kernel'])}. "
                             "The files must match the SHA-256 pinned in setup/toolkit.json")
    parser.add_argument("--no-boot-check", action="store_true", help="do not start Windows once to check it")
    parser.add_argument("--keep-work", action="store_true", help="keep the work folder (for debugging)")
    args = parser.parse_args(argv)
    try:
        install(args.media, args.machine, args.user, args.timeout, not args.no_boot_check, args.keep_work,
                freedos_source=args.freedos_source)
        return 0
    except (SetupError, media.MediaError, fat.FatError, toolkit.ToolkitError, qemu.QemuError, ValueError) as error:
        print(f"neo3x-setup: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
