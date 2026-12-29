# SPDX-License-Identifier: GPL-2.0-or-later
"""Reads 16-bit Windows programs and libraries (the NE file format): their
segments, the functions they export and those they import."""
import collections
import pathlib
import struct


class NotNe(ValueError):
    pass


Segment = collections.namedtuple("Segment", "sector length flags minimum")
Relocation = collections.namedtuple("Relocation", "kind target offset module entry additive")
# Of Relocation.target
INTERNAL, BY_ORDINAL, BY_NAME, OSFIXUP = range(4)


class NeFile:
    def __init__(self, source):
        self.data = data = source if isinstance(source, bytes) else pathlib.Path(source).read_bytes()
        if data[:2] != b"MZ" or len(data) < 0x40:
            raise NotNe("no MZ header")
        self.header = h = struct.unpack_from("<I", data, 0x3C)[0]
        if data[h:h + 2] != b"NE":
            raise NotNe("no NE header")
        self.flags, self.data_segment = struct.unpack_from("<HH", data, h + 0x0C)
        self.start_ip, self.start_segment = struct.unpack_from("<HH", data, h + 0x14)
        count, modules = struct.unpack_from("<HH", data, h + 0x1C)
        segments, _, self._resident, module_table, self._imported = struct.unpack_from("<HHHHH", data, h + 0x22)
        self._non_resident = struct.unpack_from("<I", data, h + 0x2C)[0]
        self.shift = struct.unpack_from("<H", data, h + 0x32)[0] or 9
        self.expected_version = struct.unpack_from("<H", data, h + 0x3E)[0]
        self.segments = [Segment(*struct.unpack_from("<HHHH", data, h + segments + 8 * i)) for i in range(count)]
        self.modules = [self._name(struct.unpack_from("<H", data, h + module_table + 2 * i)[0]).upper()
                        for i in range(modules)]

    def _name(self, offset):
        at = self.header + self._imported + offset
        return self.data[at + 1:at + 1 + self.data[at]].decode("latin-1")

    def _name_table(self, at):
        while self.data[at]:
            end = at + 1 + self.data[at]
            yield self.data[at + 1:end].decode("latin-1"), struct.unpack_from("<H", self.data, end)[0]
            at = end + 2

    @property
    def name(self):
        return next(self._name_table(self.header + self._resident))[0]

    def names(self):
        """{ordinal: name} of the exports that have one."""
        tables = [self.header + self._resident] + ([self._non_resident] if self._non_resident else [])
        # The first entry of each table is the module's name or description.
        return {ordinal: name for at in tables for name, ordinal in list(self._name_table(at))[1:]}

    def entries(self):
        """{ordinal: (segment number, offset)}; segment 0FEh holds constants."""
        at = self.header + struct.unpack_from("<H", self.data, self.header + 0x04)[0]
        result, ordinal = {}, 1
        while self.data[at]:
            count, kind = self.data[at], self.data[at + 1]
            at += 2
            for _ in range(count):
                if kind == 0xFF:  # movable: flags, INT 3Fh, segment, offset
                    result[ordinal] = (self.data[at + 3], struct.unpack_from("<H", self.data, at + 4)[0])
                    at += 6
                elif kind:  # fixed: flags, offset
                    result[ordinal] = (kind, struct.unpack_from("<H", self.data, at + 1)[0])
                    at += 3
                ordinal += 1
        return result

    def segment_data(self, number):
        s = self.segments[number - 1]
        at = s.sector << self.shift
        return self.data[at:at + (s.length or 0x10000)] if s.sector else b""

    def relocations(self, number):
        s = self.segments[number - 1]
        if not s.sector or not s.flags & 0x100:
            return
        at = (s.sector << self.shift) + (s.length or 0x10000)
        for i in range(struct.unpack_from("<H", self.data, at)[0]):
            kind, flags, offset, a, b = struct.unpack_from("<BBHHH", self.data, at + 2 + 8 * i)
            target = flags & 3
            module = self.modules[a - 1] if target in (BY_ORDINAL, BY_NAME) else a
            yield Relocation(kind & 15, target, offset, module, self._name(b) if target == BY_NAME else b,
                             bool(flags & 4))

    def imports(self):
        """{module: set of ordinals and names}"""
        result = collections.defaultdict(set)
        for number in range(1, len(self.segments) + 1):
            for r in self.relocations(number):
                if r.target in (BY_ORDINAL, BY_NAME):
                    result[r.module].add(r.entry)
        return dict(result)
