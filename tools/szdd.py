# SPDX-License-Identifier: GPL-2.0-or-later
"""Expands files of Windows' disks, whose names end with an underscore.

    szdd.py FILE.DR_ FILE.DRV

The format (SZDD) is LZSS: a byte of flags for each eight items, the lowest bit
first. A 1 is a byte as it is; a 0 are two bytes: 12 bits for a place in the
last 4096 bytes, which begin as blanks, and 4 for the length less 3."""
import pathlib
import sys

SIGNATURE = b"SZDD\x88\xf0\x27\x33A"
WINDOW = 4096


def expand(data):
    if data[:len(SIGNATURE)] != SIGNATURE:
        raise ValueError("it is not a compressed file of Windows' disks (SZDD)")
    size = int.from_bytes(data[10:14], "little")
    window, place, written, at = bytearray(b" " * WINDOW), WINDOW - 16, bytearray(), 14
    while len(written) < size and at < len(data):
        flags, at = data[at], at + 1
        for bit in range(8):
            if flags >> bit & 1:
                piece, at = data[at:at + 1], at + 1
            elif at + 1 < len(data):
                start, count = data[at] | (data[at + 1] & 0xF0) << 4, (data[at + 1] & 15) + 3
                piece, at = None, at + 2
            else:
                break
            for step in range(count if piece is None else len(piece)):
                byte = window[(start + step) % WINDOW] if piece is None else piece[step]
                written.append(byte)
                window[place] = byte
                place = (place + 1) % WINDOW
    if len(written) < size:
        raise ValueError("the compressed file ends too early")
    return bytes(written[:size])


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    pathlib.Path(sys.argv[2]).write_bytes(expand(pathlib.Path(sys.argv[1]).read_bytes()))
