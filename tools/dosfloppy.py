# SPDX-License-Identifier: GPL-2.0-or-later
"""Makes a boot floppy of MS-DOS 6.22 for w31run.py, from the user's own setup disks:

    dosfloppy.py DISKS OUT.img

DISKS is a folder with Disk1.img, which is only read. The floppy has DOS itself and COMMAND.COM."""
import argparse
import pathlib
import shutil
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "setup")]

import fat  # noqa: E402

SYSTEM_FILES, SHELL = ("IO.SYS", "MSDOS.SYS"), "COMMAND.COM"


def find_disk(folder):
    found = [path for path in pathlib.Path(folder).rglob("*") if path.name.lower() in ("disk1.img", "disk1.ima")]
    if len(found) != 1:
        raise fat.FatError(f"{len(found)} files Disk1.img in {folder}: the first setup disk of MS-DOS 6.22 is needed")
    return found[0]


def boot_floppy(disks, out):
    """The floppy as the file `out`"""
    with tempfile.TemporaryDirectory(prefix="neo3x-dos-") as folder:
        image = pathlib.Path(folder) / "dos.img"
        shutil.copyfile(find_disk(disks), image)
        for name in fat.mtools("mdir", "-b", "-i", image, "::/").split():
            if name.removeprefix("::/") not in (*SYSTEM_FILES, SHELL):
                fat.mtools("mdel", "-i", image, name)
        fat.mtools("mattrib", "-i", image, "+h", "+s", *(f"::/{name}" for name in SYSTEM_FILES))  # as DOS leaves them on its disks
        shutil.copyfile(image, out)
    return pathlib.Path(out)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("disks")
    parser.add_argument("out")
    args = parser.parse_args(argv)
    try:
        boot_floppy(args.disks, args.out)
        return 0
    except (fat.FatError, OSError) as error:
        print(f"dosfloppy: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
