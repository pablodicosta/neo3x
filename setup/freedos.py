# SPDX-License-Identifier: GPL-2.0-or-later
"""FreeDOS boot floppies: the FreeDOS kernel and FreeCOM from the pinned
toolkit, with a FAT12 boot sector assembled (nasm) from the kernel's own
sources, boot/boot.asm."""
import io
import pathlib
import subprocess
import tempfile
import zipfile

import fat
import toolkit


def _crlf(text):
    return text.replace("\r\n", "\n").replace("\n", "\r\n").encode("ascii")


def boot_sector(kernel_zip, cache=None):
    """The FAT12 boot sector that loads KERNEL.SYS, assembled once and cached."""
    cache = pathlib.Path(cache or toolkit.cache_dir())
    target = cache / f"{toolkit.sha256(kernel_zip)[:16]}-fat12-boot.bin"
    if target.exists():
        return target.read_bytes()
    sources = zipfile.ZipFile(io.BytesIO(toolkit.read_member(kernel_zip, "SOURCE/KERNEL/SOURCES.ZIP")))
    with tempfile.TemporaryDirectory() as folder:
        asm = pathlib.Path(folder, "boot.asm")
        asm.write_bytes(sources.read("boot/boot.asm"))
        out = pathlib.Path(folder, "boot.bin")
        done = subprocess.run(["nasm", "-f", "bin", "-DISFAT12", str(asm), "-o", str(out)],
                              capture_output=True, text=True)
        if done.returncode:
            raise toolkit.ToolkitError(f"nasm could not assemble the FreeDOS boot sector: {done.stderr.strip()}")
        data = out.read_bytes()
    if len(data) != fat.SECTOR or data[510:512] != b"\x55\xaa":
        raise toolkit.ToolkitError("the assembled FreeDOS boot sector is not a boot sector")
    cache.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
    return data


PACKAGES = ("freedos-kernel", "freedos-freecom")


def boot_floppy(path, config_sys, autoexec_bat, label, source=None, log=print):
    """A FreeDOS floppy that boots, reads CONFIG.SYS and runs AUTOEXEC.BAT.
    source: where to get the FreeDOS packages instead of the pinned URLs
    (a mirror's base URL or a local folder; see toolkit.location)."""
    kernel_zip, freecom_zip = (toolkit.fetch(name, source=source, log=log) for name in PACKAGES)
    fat.create_floppy(path, boot_sector(kernel_zip), {
        "KERNEL.SYS": toolkit.read_member(kernel_zip, "BIN/KERNL386.SYS"),
        "COMMAND.COM": toolkit.read_member(freecom_zip, "BIN/COMMAND.COM"),
        "CONFIG.SYS": _crlf(config_sys),
        "AUTOEXEC.BAT": _crlf(autoexec_bat),
    }, label)
