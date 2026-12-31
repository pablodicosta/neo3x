# SPDX-License-Identifier: GPL-2.0-or-later
"""Compares sounds: what neo3x hands to the host (--sound) with where it comes from."""
import pathlib
import struct

HOST_RATE = 44100  # what neo3x writes, with two channels of 16 bits


def read(path):
    """(samples a second, [samples of the left channel, as 16 bits])"""
    data, at, form = pathlib.Path(path).read_bytes(), 12, None
    while at + 8 <= len(data):
        size = struct.unpack_from("<I", data, at + 4)[0]
        name, body = data[at:at + 4], data[at + 8:at + 8 + size]
        if name == b"fmt ":
            form = struct.unpack_from("<HHIIHH", body)
        elif name == b"data":
            samples = [(byte - 128) * 256 for byte in body] if form[5] == 8 else [s for s, in struct.iter_unpack("<h", body[:len(body) // 2 * 2])]
            return form[2], samples[::form[1]]
        at += 8 + size + size % 2
    raise ValueError(f"{path} has no sound in it")


def place_in(played, sound, rate):
    """Where in `played`, at the host's rate, all of `sound` is, sample by sample; None if it is not."""
    step = HOST_RATE // rate
    first = next(number for number, sample in enumerate(sound) if abs(sample) > 2000)
    for start in range(first * step, len(played) - (len(sound) - 1 - first) * step):
        if played[start] == sound[first] and played[start - first * step::step][:len(sound)] == sound:
            return start - first * step
    return None


def loudest(samples, seconds):
    """The loudest sample of each second from the first on"""
    return [max(map(abs, samples[i * HOST_RATE:(i + 1) * HOST_RATE]), default=0) for i in range(seconds)]
