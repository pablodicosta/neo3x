# SPDX-License-Identifier: GPL-2.0-or-later
"""The disks that the tests put into drives: images of floppies and CDs, always
with the same bytes for the same files."""
import os
import pathlib
import struct
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "setup"))

import fat  # noqa: E402

SECTOR, RAW_SECTOR = 2048, 2352  # of a CD: the data in it, and all of it
FRAMES = 75  # sectors in a second
LEAST_SECTORS = 4 * FRAMES  # the shortest track of a real CD
DATE = (1992, 4, 6, 10, 20, 30)
BOOT_SECTOR = (b"\xeb\x3c\x90NEO3X   ").ljust(510, b"\0") + b"\x55\xaa"


def floppy(path, label, files, protected=False, kilobytes=1440):
    """files: {"SUB\\\\NAME.TXT": bytes}. protected: nobody may write to the image."""
    path = pathlib.Path(path)
    if path.exists():
        path.chmod(0o644)
    seconds = time.mktime((*DATE, 0, 0, -1))
    fat.MTOOLS_ENV["SOURCE_DATE_EPOCH"] = str(int(seconds))  # the time of the label and the folders
    boot = path.with_name("boot")
    boot.write_bytes(BOOT_SECTOR)
    fat.mtools("mformat", "-i", path, "-C", "-f", kilobytes, "-N", "19920406", "-B", boot, "-v", label, "::")
    boot.unlink()
    for folder in dict.fromkeys(name.rpartition("\\")[0] for name in files if "\\" in name):
        fat.make_dir(path, 0, folder)
    staged = path.with_name("stage")
    for name, contents in files.items():
        staged.write_bytes(contents)
        os.utime(staged, (seconds, seconds))
        fat.mtools("mcopy", "-m", "-i", path, staged, "::" + name.replace("\\", "/"))
        staged.unlink()
    path.chmod(0o444 if protected else 0o644)
    return path


def faults(path):
    """What is wrong with the files of a floppy's image: [] if nothing is."""
    image = pathlib.Path(path).read_bytes()
    sector, cluster, reserved, fats, entries, sectors, _, fat_sectors = struct.unpack_from("<HBHBHHBH", image, 11)
    tables = [image[(reserved + i * fat_sectors) * sector:(reserved + (i + 1) * fat_sectors) * sector] for i in range(fats)]
    found = [] if len(set(tables)) == 1 else ["the tables of clusters are not the same"]
    root = (reserved + fats * fat_sectors) * sector
    data, size = root + entries * 32, cluster * sector
    count, used = (sectors * sector - data) // size, {}

    def after(number):
        pair = struct.unpack_from("<H", tables[0], number * 3 // 2)[0]
        return pair >> 4 if number & 1 else pair & 0xFFF

    def chain(first, name):
        numbers = []
        while 2 <= first < count + 2 and first not in used:
            used[first] = name
            numbers.append(first)
            first = after(first)
        if first in used or (numbers and first < 0xFF8):
            found.append(f"{name}: its clusters go on with {first}, which belongs to {used.get(first, 'nobody')}")
        return numbers

    def folder(contents, name, own, parent):
        for at in range(0, len(contents), 32):
            entry = contents[at:at + 32]
            if not entry[0]:
                if any(contents[at::32]):
                    found.append(f"{name}: something is behind its end")
                return
            first, length = struct.unpack_from("<HI", entry, 26)
            full = f"{name}\\{entry[:11].decode('cp437')}"
            if entry[0] == 0xE5:
                continue
            if entry[0] == ord("."):
                if first != (parent if entry[1] == ord(".") else own):
                    found.append(f"{full}: leads to {first}")
                continue
            numbers = chain(first, full)
            if entry[11] & 0x10:
                folder(b"".join(image[data + (n - 2) * size:data + (n - 1) * size] for n in numbers), full, first, own)
            elif len(numbers) != -(-length // size):
                found.append(f"{full}: {length} bytes in {len(numbers)} clusters")

    folder(image[root:data], "A:", 0, 0)
    lost = [number for number in range(2, count + 2) if after(number) and number not in used]
    return found + ([f"clusters that belong to nobody: {lost}"] if lost else [])


def _both(number, size):  # in both orders of bytes, as ISO 9660 has it
    return number.to_bytes(size, "little") + number.to_bytes(size, "big")


def _record(name, place, size, folder):
    date = bytes([DATE[0] - 1900, *DATE[1:], 0])
    record = b"\0" + _both(place, 4) + _both(size, 4) + date + bytes([2 if folder else 0, 0, 0]) + _both(1, 2) + bytes([len(name)]) + name
    record += b"\0" * (len(record) % 2 == 0)  # with its length in front, an even number
    return bytes([len(record) + 1]) + record


def iso(label, files):
    """The bytes of a CD's data track with these files, {"SUB\\\\NAME.TXT": bytes}, as ISO 9660."""
    folders = ["", *dict.fromkeys(name.rpartition("\\")[0] for name in files if "\\" in name)]
    first = 20  # behind the descriptors and the two tables of paths
    places, at = {}, first + len(folders)
    for name, contents in files.items():
        places[name] = at
        at += max(1, -(-len(contents) // SECTOR))
    where = {folder: first + number for number, folder in enumerate(folders)}

    def listing(folder):
        parent = folder.rpartition("\\")[0]
        records = [_record(b"\0", where[folder], SECTOR, True), _record(b"\1", where[parent], SECTOR, True)]
        inside = [(name.rpartition("\\")[2], name, True) for name in folders if name and name.rpartition("\\")[0] == folder]
        inside += [(name.rpartition("\\")[2], name, False) for name in files if name.rpartition("\\")[0] == folder]
        records += [_record(short.encode() if is_folder else f"{short};1".encode(), where[name] if is_folder else places[name],
                            SECTOR if is_folder else len(files[name]), is_folder) for short, name, is_folder in sorted(inside)]
        return b"".join(records).ljust(SECTOR, b"\0")

    def paths(order):
        table = b""
        for folder in folders:
            name = folder.rpartition("\\")[2].encode() or b"\0"
            table += struct.pack(f"{order}BBIH", len(name), 0, where[folder], folders.index(folder.rpartition("\\")[0]) + 1) + name + b"\0" * (len(name) % 2)
        return table

    table = paths("<")
    stamp = "{:04}{:02}{:02}{:02}{:02}{:02}00".format(*DATE).encode() + b"\0"
    descriptor = b"\1CD001\1\0" + b"NEO3X".ljust(32) + label.encode().ljust(32) + bytes(8) + _both(at, 4) + bytes(32)
    descriptor += _both(1, 2) + _both(1, 2) + _both(SECTOR, 2) + _both(len(table), 4)
    descriptor += struct.pack("<II", 18, 0) + struct.pack(">II", 19, 0) + _record(b"\0", first, SECTOR, True)
    descriptor += b" " * (128 * 4 + 37 * 3) + stamp + stamp + b"0" * 16 + b"\0" + stamp + b"\1"
    sectors = [bytes(SECTOR * 16), descriptor, b"\xffCD001\1", table, paths(">"), *(listing(folder) for folder in folders), *files.values()]
    image = b"".join(part.ljust(max(1, -(-len(part) // SECTOR)) * SECTOR, b"\0") for part in sectors)
    return image.ljust(LEAST_SECTORS * SECTOR, b"\0")


def raw(data, header, sector_bytes=RAW_SECTOR, mode=1):
    """The data of a CD with what lies around each sector on it: `header` bytes in front."""
    rest = bytes(sector_bytes - header - SECTOR)
    front = (b"\0" + b"\xff" * 10 + b"\0\0\0\0" + bytes([mode])).ljust(24, b"\0")[24 - header if header < 16 else 0:][:header]
    return b"".join(front + data[at:at + SECTOR] + rest for at in range(0, len(data), SECTOR))


def sound(track, sectors):
    """A track of sound: on the left always the number of the track times 1000, on the
    right the second times 100, so that what is heard says where it comes from."""
    return b"".join(struct.pack("<hh", track * 1000, sector // FRAMES * 100) * (RAW_SECTOR // 4) for sector in range(sectors))


def mixed_cd(sheet, label, files, seconds):
    """A CUE sheet with its two files: the data as track 1, and a track of sound for
    each number of seconds, with a gap of two seconds in front of the first and none between them."""
    sheet = pathlib.Path(sheet)
    data, music = sheet.with_suffix(".iso"), sheet.with_suffix(".bin")
    data.write_bytes(iso(label, files))
    lines, at = [f'FILE "{data.name}" BINARY', "  TRACK 01 MODE1/2048", "    INDEX 01 00:00:00", f'FILE "{music.name}" BINARY'], 0
    with music.open("wb") as file:
        for track, length in enumerate(seconds, 2):
            lines += [f"  TRACK {track:02} AUDIO", *(["    PREGAP 00:02:00"] if track == 2 else []), f"    INDEX 01 00:{at:02}:00"]
            file.write(sound(track, length * FRAMES))
            at += length
    sheet.write_text("\n".join(lines) + "\n")
    return sheet
