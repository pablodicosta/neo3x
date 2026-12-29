# SPDX-License-Identifier: GPL-2.0-or-later
"""Compares pictures of the original's screen (640x480, 16 colours, VGA) with
those of neo3x (24 bits a pixel)."""
import pathlib

# How the VGA of the reference VM shows the colours that Windows asks for
VGA = {"C0C7C8": "C0C0C0", "87888F": "808080", "0000A8": "000080", "00A857": "008000", "57A8A8": "008080",
       "A80057": "800000", "A857A8": "800080", "A8A857": "808000"}


def read(path):
    """(width, height, [a pixel's three bytes]) of a PPM file."""
    kind, size, most, pixels = pathlib.Path(path).read_bytes().split(b"\n", 3)
    width, height = map(int, size.split())
    if (kind, most, len(pixels)) != (b"P6", b"255", width * height * 3):
        raise ValueError(f"{path} is not a complete PPM file of 24 bits a pixel")
    return width, height, [pixels[at:at + 3] for at in range(0, len(pixels), 3)]


def difference(original, neo3x):
    """In words where they differ, or nothing."""
    width, height, expected = read(original)
    if read(neo3x)[:2] != (width, height):
        return "the sizes differ"
    meant = {bytes.fromhex(shown): bytes.fromhex(color) for shown, color in VGA.items()}
    expected = [meant.get(pixel, pixel) for pixel in expected]
    places = [divmod(at, width) for at, pixels in enumerate(zip(expected, read(neo3x)[2], strict=True))
              if pixels[0] != pixels[1]]
    if not places:
        return ""
    lines, columns = zip(*places, strict=True)
    at = lines[0] * width + columns[0]
    return (f"{len(places)} pixels differ, between {min(columns)},{min(lines)} and {max(columns)},{max(lines)}; the first, "
            f"{columns[0]},{lines[0]}, is {read(neo3x)[2][at].hex()} in {neo3x} and {expected[at].hex()} in {original}")
