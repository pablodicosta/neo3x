// SPDX-License-Identifier: GPL-2.0-or-later
#include "kernel/ne_builder.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include "cpu/bytes.h"
#include "kernel/module.h"

namespace neo3x
{

namespace
{

// The resource table of an NE file as it stands, with the places of the
// resources in `places`; all empty if the file has none or is cut off.
std::vector<uint8_t> ResourceTable(const std::vector<uint8_t> &file, std::vector<unsigned> &places)
{
    constexpr unsigned HeaderPointer = 0x3c, TypeSize = 8, EntrySize = 12;
    const auto word = [&](size_t at) { return at + 2 <= file.size() ? Load16(&file[at]) : uint16_t(0); };
    const size_t header = word(HeaderPointer) | size_t(word(HeaderPointer + 2)) << 16;
    const unsigned begin = word(header + table::Resources), end = word(header + table::ResidentNames);
    if (begin >= end || header + end > file.size())
        return {};
    std::vector<uint8_t> result(file.begin() + long(header + begin), file.begin() + long(header + end));
    const auto own = [&](size_t at) { return at + 2 <= result.size() ? Load16(&result[at]) : uint16_t(0); };
    for (size_t type = 2; own(type);)
    {
        const size_t entries = type + TypeSize;
        type = entries + size_t(own(type + 2)) * EntrySize;
        if (type > result.size())
        {
            places.clear();
            return {};
        }
        for (size_t entry = entries; entry < type; entry += EntrySize)
            places.push_back(unsigned(entry));
    }
    return result;
}

} // namespace

std::vector<uint8_t> BuiltInModule::File() const
{
    constexpr unsigned Header = 0x40, Shift = 4, Alignment = 1 << Shift, SegmentCount = 2;
    std::vector<uint8_t> file(Header + table::HeaderSize, 0);
    const auto word = [&](unsigned value) {
        file.push_back(uint8_t(value));
        file.push_back(uint8_t(value >> 8));
    };
    const auto text = [&](const std::string &value) {
        file.push_back(uint8_t(value.size()));
        file.insert(file.end(), value.begin(), value.end());
    };
    const auto set = [&](unsigned field, unsigned value) { Store16(&file[Header + field], value); };
    const auto here = [&] { return unsigned(file.size()) - Header; };

    set(table::Segments, here());
    const size_t segment_table = file.size();
    file.resize(file.size() + SegmentCount * 8);
    set(table::Resources, here());
    const size_t resource_table = file.size();
    std::vector<unsigned> places;
    const std::vector<uint8_t> copied = ResourceTable(resources, places);
    file.insert(file.end(), copied.begin(), copied.end());
    set(table::ResidentNames, here());
    text(name);
    word(0);
    std::map<unsigned, const Name *> by_ordinal;
    for (const Name &one : exports)
    {
        text(one.name);
        word(one.ordinal);
        by_ordinal[one.ordinal] = &one;
    }
    file.push_back(0);
    set(table::Imports, here()); // none
    set(table::ImportedNames, here());
    file.push_back(0);
    set(table::Entries, here());
    unsigned next = 1;
    for (const auto &[ordinal, one] : by_ordinal)
    {
        for (; next < ordinal; ++next)
            word(1); // a bundle of one entry that nobody has
        file.insert(file.end(), {1, one->segment, 1});
        word(one->offset);
        ++next;
    }
    file.push_back(0);

    const std::vector<uint8_t> *const contents[SegmentCount] = {&code, &data};
    for (unsigned i = 0; i < SegmentCount; ++i)
    {
        file.resize((file.size() + Alignment - 1) / Alignment * Alignment);
        uint8_t *const entry = &file[segment_table + i * 8];
        const auto size = unsigned(contents[i]->size());
        Store16(entry + table::Sector, unsigned(file.size() >> Shift));
        Store16(entry + table::Length, size);
        Store16(entry + table::SegmentFlags, table::Preload | (i + 1 == DataSegment ? table::IsData : 0));
        Store16(entry + table::Room, size);
        file.insert(file.end(), contents[i]->begin(), contents[i]->end());
    }
    for (const unsigned place : places)
    {
        // Place and length are in units of the table's own.
        const unsigned unit = 1u << (Load16(&file[resource_table]) & 15);
        const size_t from = size_t(Load16(&file[resource_table + place])) * unit,
                     length = size_t(Load16(&file[resource_table + place + 2])) * unit;
        file.resize((file.size() + unit - 1) / unit * unit);
        Store16(&file[resource_table + place], unsigned(file.size() / unit));
        const size_t begin = std::min(from, resources.size()), end = std::min(from + length, resources.size());
        file.insert(file.end(), resources.begin() + long(begin), resources.begin() + long(end));
    }

    Store16(file.data(), 0x5a4d);
    Store16(&file[0x18], 0x40);
    Store32(&file[0x3c], Header);
    set(0, 0x454e);
    set(2, 5); // the linker's version
    set(table::Flags, table::IsLibrary | 0x300 | 1);
    set(table::DataSegment, DataSegment);
    set(table::SegmentCount, SegmentCount);
    set(table::Shift, Shift);
    file[Header + 0x36] = 2; // for Windows
    set(table::ExpectedVersion, 0x030a);
    return file;
}

} // namespace neo3x
