# SPDX-License-Identifier: GPL-2.0-or-later
"""FAT floppies and hard disk images, through mtools.

Names are written as plain 8.3 entries (no long names), as DOS and Windows
3.1 expect. The hard disk has one primary FAT16 partition with a CHS
geometry of 16 heads and 63 sectors, which is what QEMU gives the disk."""
import os
import pathlib
import struct
import subprocess

SECTOR = 512
HEADS, SECTORS_PER_TRACK = 16, 63
PARTITION_START = SECTORS_PER_TRACK            # the first sector of cylinder 0, head 1
PARTITION_OFFSET = PARTITION_START * SECTOR
FLOPPY_BYTES = 1474560
MTOOLS_ENV = dict(os.environ, MTOOLS_NO_VFAT="1", MTOOLS_SKIP_CHECK="1")


class FatError(RuntimeError):
    pass


def mtools(*args):
    done = subprocess.run([str(a) for a in args], capture_output=True, text=True, env=MTOOLS_ENV)
    if done.returncode:
        raise FatError(f"{args[0]} failed: {(done.stderr or done.stdout).strip()}")
    return done.stdout


def volume(image, offset=0):
    return f"{image}@@{offset}" if offset else str(image)


def _chs(lba):
    cylinder, rest = divmod(lba, HEADS * SECTORS_PER_TRACK)
    head, sector = divmod(rest, SECTORS_PER_TRACK)
    return bytes([head, (sector + 1) | ((cylinder >> 2) & 0xC0), cylinder & 0xFF])


def create_hard_disk(path, cylinders=260, label="NEO3X"):
    """A raw disk of whole cylinders (260: about 128 MB) with one FAT16
    partition. Returns the byte offset of the partition, for volume()."""
    total = cylinders * HEADS * SECTORS_PER_TRACK
    count = total - PARTITION_START
    mbr = bytearray(SECTOR)
    mbr[446:462] = struct.pack("<B3sB3sII", 0x80, _chs(PARTITION_START), 0x06, _chs(total - 1),
                               PARTITION_START, count)
    mbr[510:512] = b"\x55\xaa"
    with open(path, "wb") as disk:
        disk.write(mbr)
        disk.truncate(total * SECTOR)
    mtools("mformat", "-i", volume(path, PARTITION_OFFSET), "-T", count, "-h", HEADS, "-s", SECTORS_PER_TRACK,
           "-H", PARTITION_START, "-v", label, "::")
    return PARTITION_OFFSET


def create_floppy(path, boot_sector, files, label):
    """A 1.44 MB floppy with the given boot sector and files ({DOS name: bytes})."""
    folder = pathlib.Path(path).parent
    sector = folder / (pathlib.Path(path).name + ".boot")
    sector.write_bytes(boot_sector)
    try:
        mtools("mformat", "-i", path, "-C", "-f", "1440", "-B", sector, "-v", label, "::")
    finally:
        sector.unlink()
    for name, data in files.items():
        write_file(path, 0, name, data)


def write_file(image, offset, dos_path, data):
    """Writes bytes to a file of the volume (its folder must exist)."""
    staged = pathlib.Path(str(image) + ".stage")
    staged.write_bytes(data)
    try:
        mtools("mcopy", "-o", "-i", volume(image, offset), staged, "::" + dos_path.replace("\\", "/"))
    finally:
        staged.unlink()


def make_dir(image, offset, dos_path):
    mtools("mmd", "-i", volume(image, offset), "::" + dos_path.replace("\\", "/"))


def copy_in(image, offset, sources, dos_dir):
    """Copies host files and folders into a folder of the volume."""
    sources = [str(s) for s in sources]
    if sources:
        mtools("mcopy", "-s", "-o", "-m", "-i", volume(image, offset), *sources, "::" + dos_dir.replace("\\", "/") + "/")


def copy_out(image, offset, dos_path, destination):
    """Copies a file or folder of the volume (with its contents) into a host folder."""
    pathlib.Path(destination).mkdir(parents=True, exist_ok=True)
    mtools("mcopy", "-s", "-n", "-m", "-i", volume(image, offset), "::" + dos_path.replace("\\", "/"), destination)


def extract_all(image, destination, offset=0):
    """Copies everything on the volume into a host folder."""
    pathlib.Path(destination).mkdir(parents=True, exist_ok=True)
    mtools("mcopy", "-s", "-n", "-m", "-i", volume(image, offset), "::*", destination)


def read_file(image, offset, dos_path):
    done = subprocess.run(["mtype", "-i", volume(image, offset), "::" + dos_path.replace("\\", "/")],
                          capture_output=True, env=MTOOLS_ENV)
    if done.returncode:
        raise FatError(f"cannot read {dos_path}: {done.stderr.decode(errors='replace').strip()}")
    return done.stdout


def is_fat_floppy(image):
    try:
        mtools("minfo", "-i", image, "::")
        return True
    except FatError:
        return False
