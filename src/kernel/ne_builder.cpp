// SPDX-License-Identifier: GPL-2.0-or-later
#include "kernel/ne_builder.h"

#include <map>

#include "cpu/bytes.h"
#include "kernel/module.h"

namespace neo3x
{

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
    set(table::Resources, here()); // none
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

    Store16(&file[0], 0x5a4d);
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
