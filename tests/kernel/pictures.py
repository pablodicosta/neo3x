# SPDX-License-Identifier: GPL-2.0-or-later
"""Compares pictures of the original's screen (640x480, 16 colours, VGA) with
those of neo3x (24 bits a pixel)."""
import pathlib

# How the VGA of the reference VM shows the colours that Windows asks for
VGA = {"C0C7C8": "C0C0C0", "87888F": "808080", "0000A8": "000080", "00A857": "008000", "57A8A8": "008080",
       "A80057": "800000", "A857A8": "800080", "A8A857": "808000"}
# Where Windows inverts a dark colour or a grey, the VGA inverts its number, and
# neo3x its bits: what neo3x shows, and what the VGA does. No other drawing makes
# these colours of neo3x's.
INVERTED = {"7FFFFF": "00FFFF", "FF7FFF": "FF00FF", "7F7FFF": "0000FF", "FFFF7F": "FFFF00", "7FFF7F": "00FF00",
            "FF7F7F": "FF0000", "3F3F3F": "808080", "7F7F7F": "C0C0C0"}


def read(path):
    """(width, height, [a pixel's three bytes]) of a PPM file."""
    kind, size, most, pixels = pathlib.Path(path).read_bytes().split(b"\n", 3)
    width, height = map(int, size.split())
    if (kind, most, len(pixels)) != (b"P6", b"255", width * height * 3):
        raise ValueError(f"{path} is not a complete PPM file of 24 bits a pixel")
    return width, height, [pixels[at:at + 3] for at in range(0, len(pixels), 3)]


def part(path, area):
    """The pixels of an area (left, top, right, bottom), in the colours that Windows asked for"""
    width, _, pixels = read(path)
    left, top, right, bottom = area
    meant = {bytes.fromhex(shown): bytes.fromhex(color) for shown, color in VGA.items()}
    return [meant.get(pixel, pixel) for y in range(top, bottom) for pixel in pixels[y * width + left:y * width + right]]


def like_neither(picture, *originals, but=()):
    """Places of a picture whose colour is that of none of the originals, as far as 6 bits for each of red,
    green and blue can tell: S3's cards have no more. but: areas that are not compared"""
    width, _, pixels = read(picture)
    meant = {bytes.fromhex(shown): bytes.fromhex(color) for shown, color in VGA.items()}
    def rough(pixel):
        return bytes(part & 0xFC for part in pixel)
    others = [[rough(meant.get(pixel, pixel)) for pixel in read(original)[2]] for original in originals]
    places = [divmod(at, width) for at, pixel in enumerate(pixels) if all(rough(pixel) != other[at] for other in others)]
    return [(x, y) for y, x in places if not any(left <= x < right and top <= y < bottom for left, top, right, bottom in but)]


def difference(original, neo3x, inverted=False, but=()):
    """In words where they differ, or nothing. inverted: colours of INVERTED count as the same.
    but: areas that are not compared, as (left, top, right, bottom)"""
    width, height, expected = read(original)
    if read(neo3x)[:2] != (width, height):
        return "the sizes differ"
    meant = {bytes.fromhex(shown): bytes.fromhex(color) for shown, color in VGA.items()}
    expected = [meant.get(pixel, pixel) for pixel in expected]
    same = {bytes.fromhex(ours): bytes.fromhex(shown) for ours, shown in INVERTED.items()} if inverted else {}
    places = [divmod(at, width) for at, (one, other) in enumerate(zip(expected, read(neo3x)[2], strict=True))
              if other != one and same.get(other) != one]
    places = [(y, x) for y, x in places if not any(left <= x < right and top <= y < bottom for left, top, right, bottom in but)]
    if not places:
        return ""
    lines, columns = zip(*places, strict=True)
    at = lines[0] * width + columns[0]
    return (f"{len(places)} pixels differ, between {min(columns)},{min(lines)} and {max(columns)},{max(lines)}; the first, "
            f"{columns[0]},{lines[0]}, is {read(neo3x)[2][at].hex()} in {neo3x} and {expected[at].hex()} in {original}")
