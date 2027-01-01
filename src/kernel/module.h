// SPDX-License-Identifier: GPL-2.0-or-later
// A loaded program or library. Its module table is in guest memory, laid out
// as in KRNL386 (docs/KERNEL.md, "The module table"); what only neo3x needs is
// here.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>


namespace neo3x
{

// Offsets in the module table, which begins like the header of the file
namespace table
{
constexpr unsigned Usage = 2, Entries = 4, Next = 6, DataSegmentEntry = 8, LoadInfo = 0x0a, Flags = 0x0c,
                   DataSegment = 0x0e, HeapSize = 0x10, StackSize = 0x12, StartIp = 0x14, StartSegment = 0x16,
                   StackPointer = 0x18, StackSegment = 0x1a, SegmentCount = 0x1c, ImportCount = 0x1e, Segments = 0x22, Resources = 0x24, ResidentNames = 0x26,
                   Imports = 0x28, ImportedNames = 0x2a, NonResidentNames = 0x2c, Shift = 0x32, ExpectedVersion = 0x3e,
                   HeaderSize = 0x40;
// An entry of the segment table
constexpr unsigned SegmentSize = 10, Sector = 0, Length = 2, SegmentFlags = 4, Room = 6, Handle = 8;
// Its flags
constexpr unsigned IsData = 1, Allocated = 2, Loaded = 4, Iterated = 8, SegmentMoveable = 0x10, Preload = 0x40, HasRelocations = 0x100,
                   SegmentDiscardable = 0x1000;
// In a program that loads itself KRNL386 takes the ring away, and marks code.
constexpr unsigned SegmentRing = 0xc00, OwnLoaderCode = 0x4000;
// Of the module's flags
constexpr unsigned IsLibrary = 0x8000, LoadedLibrary = 0x4000, LoadsItself = 0x800, HasData = 0x40;
} // namespace table

struct Module
{
    static constexpr uint8_t ConstantSegment = 0xfe;

    struct Entry
    {
        uint8_t segment = 0; // 0: no such entry
        uint8_t flags = 0;   // 1 exported, and:
        static constexpr uint8_t OwnData = 2; // it uses the module's own data segment
        uint16_t offset = 0;
    };

    uint16_t handle = 0; // the selector of its table
    std::string name, path;
    std::vector<uint8_t> file;
    std::vector<Module *> imports; // null: one that was removed before this one
    std::vector<Entry> entries; // by ordinal - 1
    bool library = false;
    bool loads_itself = false; // all segments but the first (own_loader.cpp)
    bool started = false; // its start function has run
    bool goes = false;    // nobody uses it, and it is being removed

    // The file's name without its directory
    std::string_view FileName() const { return std::string_view(path).substr(path.rfind('\\') + 1); }
};

} // namespace neo3x
