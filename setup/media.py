# SPDX-License-Identifier: GPL-2.0-or-later
"""The Windows 3.1 media the user gives the installer, found and gathered.

Accepted: floppy images (as files, or a folder holding them); a folder with
the disks' contents (one folder per disk, or all merged); an installed
WINDOWS folder. The media are only read: images are copied before mtools
opens them, files are copied into the work folder."""
import dataclasses
import filecmp
import pathlib
import re
import shutil
import struct

import fat

IMAGE_SUFFIXES = {".img", ".ima", ".vfd", ".flp", ".dsk"}
INSTALLED_FILES = ("WIN.COM", "WIN.INI", "SYSTEM.INI", "PROGMAN.EXE", "SYSTEM/KRNL386.EXE", "SYSTEM/USER.EXE",
                   "SYSTEM/GDI.EXE")


class MediaError(RuntimeError):
    pass


@dataclasses.dataclass
class Media:
    kind: str            # "disks": Setup runs; "installed": the folder is imported
    root: pathlib.Path   # the merged disk files, or the WINDOWS folder
    version: str
    description: str


def natural_key(path):
    return [int(part) if part.isdigit() else part.lower() for part in re.split(r"(\d+)", pathlib.Path(path).name)]


def find(folder, relative):
    """The path of a file or folder, each part matched without regard to case."""
    current = pathlib.Path(folder)
    for part in pathlib.PurePosixPath(relative).parts:
        if not current.is_dir():
            return None
        current = next((child for child in current.iterdir() if child.name.upper() == part.upper()), None)
        if current is None:
            return None
    return current


def ini_sections(text):
    """{section name (lower case): [lines]} of an INF/INI file, comments and blank lines left out."""
    sections, current = {}, None
    for raw in text.splitlines():
        line = raw.split(";", 1)[0].strip() if not raw.lstrip().startswith('"') else raw.strip()
        if not line:
            continue
        if line.startswith("[") and line.endswith("]"):
            current = sections.setdefault(line[1:-1].strip().lower(), [])
        elif current is not None:
            current.append(line)
    return sections


def _refuse(what, version):
    raise MediaError(f"{what} Windows {version}; neo3x supports Windows 3.1 for now")


def _is_for_workgroups(sections):
    return "workgroups" in " ".join(sections.get("setup", [])).lower()


def _check_setup_inf(merged):
    inf = find(merged, "SETUP.INF")
    if inf is None or find(merged, "SETUP.EXE") is None:
        raise MediaError("no SETUP.EXE and SETUP.INF: these are not Windows 3.1 setup disks")
    sections = ini_sections(inf.read_text(encoding="cp437"))
    values = {key.strip().lower(): value.strip().strip('"')
              for key, value in (line.split("=", 1) for line in sections.get("data", []) if "=" in line)}
    version = values.get("version", "")
    if _is_for_workgroups(sections):
        _refuse("these are the disks of", f"for Workgroups {version}")
    if not re.fullmatch(r"3\.1(\.\d+)?", version):
        _refuse("these are the disks of", version or "of an unknown version")
    disks = []
    for line in sections.get("disks", []):
        number, _, rest = line.partition("=")
        fields = [f.strip().strip('"') for f in rest.split(",")]
        if len(fields) >= 3 and fields[2]:
            disks.append((number.strip(), fields[1], fields[2]))
    missing = [f"{label} (no file {marker.upper()})" for _, label, marker in disks if find(merged, marker) is None]
    if missing:
        raise MediaError("these Windows 3.1 disks are missing: " + "; ".join(missing))
    return version, len(disks)


def _merge(sources, merged):
    """Copies the files of each source folder into one folder, names in upper case."""
    merged.mkdir(parents=True, exist_ok=True)
    origin = {}
    for source in sources:
        for file in sorted(p for p in source.rglob("*") if p.is_file()):
            relative = pathlib.Path(*[part.upper() for part in file.relative_to(source).parts])
            target = merged / relative
            if target.exists():
                if not filecmp.cmp(file, target, shallow=False):
                    raise MediaError(f"{relative} differs between {origin[relative]} and {file}")
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(file, target)
            origin[relative] = file


def _from_images(images, work):
    folders = []
    for n, image in enumerate(images, 1):
        copy = work / "images" / f"disk{n:02}.img"
        copy.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(image, copy)
        if not fat.is_fat_floppy(copy):
            raise MediaError(f"{image} is not a FAT floppy image")
        folder = work / "disks" / f"disk{n:02}"
        fat.extract_all(copy, folder)
        folders.append(folder)
    return _from_folders(folders, work, f"{len(images)} floppy images")


def _from_folders(folders, work, description):
    merged = work / "merged"
    _merge(folders, merged)
    version, disks = _check_setup_inf(merged)
    return Media("disks", merged, version, f"{description}, {disks} disks")


def _file_version(file):
    """(3, 10) for a file of Windows 3.1: from its resource VERSIONINFO, or None."""
    data = file.read_bytes()
    at = data.find(struct.pack("<I", 0xfeef04bd))  # VS_FIXEDFILEINFO: this, its own version, the file's
    if at < 0 or at + 12 > len(data):
        return None
    minor, major = struct.unpack_from("<HH", data, at + 8)
    return major, minor


def _installed(folder):
    missing = [name for name in INSTALLED_FILES if find(folder, name) is None]
    if missing:
        raise MediaError(f"{folder} looks like a Windows folder but has no {', '.join(missing)}")
    # The two that neo3x runs as they are; the update to 3.11 replaced them.
    for name in ("SYSTEM/USER.EXE", "SYSTEM/GDI.EXE"):
        version = _file_version(find(folder, name))
        if version is None:
            raise MediaError(f"{folder}: {name} does not say its version, as that of Windows 3.1 does")
        if version != (3, 10):
            _refuse(f"{folder} ({name}) is", f"{version[0]}.{version[1]:02}")
    setup_inf = find(folder, "SYSTEM/SETUP.INF")  # Setup leaves it there
    if setup_inf and _is_for_workgroups(ini_sections(setup_inf.read_text(encoding="cp437"))):
        _refuse(f"{folder} (SYSTEM/SETUP.INF) is", "for Workgroups")
    return Media("installed", folder, "3.1", f"installed Windows folder {folder}")


def gather(paths, work):
    """Finds the media among the given paths; disk files go to work/merged."""
    paths = [pathlib.Path(p) for p in paths]
    work = pathlib.Path(work)
    for path in paths:
        if not path.exists():
            raise MediaError(f"{path} does not exist")
    if paths and all(p.is_file() for p in paths):
        return _from_images(sorted(paths, key=natural_key), work)
    if len(paths) != 1:
        raise MediaError("give floppy image files, or one folder")
    folder = paths[0]
    if find(folder, "WIN.COM") is not None and find(folder, "SYSTEM") is not None:
        return _installed(folder)
    images = sorted((p for p in folder.iterdir() if p.is_file() and p.suffix.lower() in IMAGE_SUFFIXES),
                    key=natural_key)
    if images:
        return _from_images(images, work)
    if find(folder, "SETUP.INF") is not None:
        return _from_folders([folder], work, "a folder of disk files")
    subfolders = sorted((p for p in folder.iterdir() if p.is_dir()), key=natural_key)
    if any(find(p, "SETUP.INF") for p in subfolders):
        return _from_folders(subfolders, work, f"{len(subfolders)} disk folders")
    raise MediaError(f"{folder}: found no Windows 3.1 disks, disk images or installation")
