// SPDX-License-Identifier: GPL-2.0-or-later
// KERNEL's functions for selectors.
#include "kernel/selector.h"
#include <cstdint>
#include <string>
#include "cpu/ldt.h"
#include "cpu/memory.h"
#include "kernel/exports.h"
#include "kernel/global_heap.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

constexpr uint32_t TileSize = 0x10000;

bool Change(Kernel &kernel, uint16_t selector, const Segment &segment)
{
    std::string error;
    return kernel.guest.ldt.Set(Ldt::Slot(selector), segment, error);
}

unsigned Tiles(const Segment &segment) { return (segment.limit >> 16) + 1; }

// Copies of a segment, one selector for each 64 KB; 0: one without a segment.
uint16_t Copy(Kernel &kernel, uint16_t selector, bool code)
{
    const Segment *found = kernel.guest.ldt.Find(selector);
    if (!found)
        return 0;
    const Segment source = *found;
    const unsigned slot = kernel.guest.ldt.Allocate(Tiles(source));
    if (!slot)
        return 0;
    for (unsigned i = 0; i < Tiles(source); ++i)
    {
        Segment tile = source;
        tile.base += i * TileSize;
        tile.limit -= i * TileSize;
        tile.code = code;
        Change(kernel, Ldt::Selector(slot + i), tile);
    }
    return Ldt::Selector(slot);
}

uint16_t AllocSelector(Kernel &kernel, uint16_t selector)
{
    const Segment *source = kernel.guest.ldt.Find(selector);
    if (source)
        return Copy(kernel, selector, source->code);
    const unsigned slot = kernel.guest.ldt.Allocate();
    return slot ? Ldt::Selector(slot) : uint16_t(0);
}

uint16_t FreeSelector(Kernel &kernel, uint16_t selector)
{
    if (GlobalHeap::Block *block = kernel.heap.Find(selector))
        return kernel.FreeForProgram(*block) ? uint16_t(0) : selector;
    if (const Segment *segment = kernel.guest.ldt.Find(selector))
        for (unsigned count = Tiles(*segment), i = 0; i < count; ++i)
            kernel.guest.ldt.Clear(Ldt::Slot(selector) + i);
    return 0;
}

// Another selector for a segment must find it where it is.
void KeepInPlace(Kernel &kernel, uint16_t selector)
{
    if (GlobalHeap::Block *block = kernel.heap.Find(selector); block && !block->locks)
        block->locks = 1;
}

uint16_t AllocDsToCsAlias(Kernel &kernel, uint16_t selector)
{
    KeepInPlace(kernel, selector);
    return Copy(kernel, selector, true);
}

uint16_t AllocCsToDsAlias(Kernel &kernel, uint16_t selector) { return Copy(kernel, selector, false); }

// Makes the second a copy of the first, code instead of data or data instead
// of code.
uint16_t PrestoChangoSelector(Kernel &kernel, uint16_t from, uint16_t to)
{
    const Segment *found = kernel.guest.ldt.Find(from);
    if (!found)
        return 0;
    Segment segment = *found;
    segment.code = !segment.code;
    Change(kernel, to, segment);
    return to | 1;
}

uint32_t GetSelectorBase(Kernel &kernel, uint16_t selector)
{
    const Segment *segment = kernel.guest.ldt.Find(selector | 4);
    return segment ? segment->base : 0;
}

// The selector keeps its limit, as when a program goes through a large block with one. What would be behind
// the guest's memory then is no part of it here.
uint16_t SetSelectorBase(Kernel &kernel, uint16_t selector, uint32_t base)
{
    constexpr uint32_t Page = 0x1000, LargestInBytes = 0xfffff;
    const Segment *found = kernel.guest.ldt.Find(selector | 4);
    if (!found)
        return 0;
    Segment segment = *found;
    segment.base = base;
    if (const uint32_t room = base < GuestMemory::Size ? GuestMemory::Size - base : 0; room && !segment.expand_down && segment.limit >= room)
        segment.limit = (room - 1 > LargestInBytes ? room & ~(Page - 1) : room) - 1;
    return Change(kernel, selector, segment) ? selector : uint16_t(0);
}

uint32_t GetSelectorLimit(Kernel &kernel, uint16_t selector)
{
    const Segment *segment = kernel.guest.ldt.Find(selector | 4);
    return segment ? segment->limit : 0;
}

uint16_t SetSelectorLimit(Kernel &kernel, uint16_t selector, uint32_t limit)
{
    if (const Segment *found = kernel.guest.ldt.Find(selector | 4))
    {
        Segment segment = *found;
        segment.limit = limit & 0xfffff;
        Change(kernel, selector, segment);
    }
    return 0;
}

uint16_t SelectorAccessRights(Kernel &kernel, uint16_t selector, uint16_t set, uint16_t value)
{
    const Segment *found = kernel.guest.ldt.Find(selector | 4);
    if (!found)
        return 0;
    Segment segment = *found;
    if (!set)
        return RightsOf(segment);
    SetRights(segment, value);
    Change(kernel, selector, segment);
    return 0;
}

// Moves the selector's segment to the pointer's paragraph plus the distance.
uint32_t LongPtrAdd(Kernel &kernel, uint32_t pointer, uint32_t distance)
{
    const auto selector = uint16_t(pointer >> 16);
    const Segment *found = kernel.guest.ldt.Find(selector);
    if (!found)
        return 0;
    if (!SetSelectorBase(kernel, selector, found->base + distance + (pointer & 0xfff0)))
        return 0;
    return uint32_t(selector) << 16 | (pointer & 15);
}

} // namespace

uint16_t RightsOf(const Segment &segment)
{
    using namespace rights;
    return uint16_t(IsSegment | (segment.code ? IsCode | (segment.readable ? WriteOrRead : 0u)
                                              : (segment.expand_down ? ExpandsDown : 0u) | (segment.writable ? WriteOrRead : 0u)) |
                    (segment.big ? IsBig : 0u) | (segment.limit > 0xfffff ? InPages : 0u));
}

void SetRights(Segment &segment, uint16_t value)
{
    segment.code = value & rights::IsCode;
    segment.readable = segment.writable = value & rights::WriteOrRead;
    segment.expand_down = !segment.code && value & rights::ExpandsDown;
    segment.big = value & rights::IsBig;
}

uint16_t AllocSelectorArray(Kernel &kernel, uint16_t count)
{
    const unsigned slot = kernel.guest.ldt.Allocate(count);
    for (unsigned i = 0; slot && i < count; ++i)
        Change(kernel, Ldt::Selector(slot + i), Segment{});
    return slot ? Ldt::Selector(slot) : uint16_t(0);
}

void AddSelectorFunctions(Exports &table)
{
    table.AddConstant(113, "__AHSHIFT", 3);
    table.AddConstant(114, "__AHINCR", 8);
    table.Add(170, "ALLOCCSTODSALIAS", AllocCsToDsAlias);
    table.Add(171, "ALLOCDSTOCSALIAS", AllocDsToCsAlias);
    table.Add(172, "ALLOCALIAS", AllocCsToDsAlias);
    table.Add(175, "ALLOCSELECTOR", AllocSelector);
    table.Add(176, "FREESELECTOR", FreeSelector);
    table.Add(177, "PRESTOCHANGOSELECTOR", PrestoChangoSelector);
    table.Add(180, "LONGPTRADD", LongPtrAdd);
    table.Add(186, "GETSELECTORBASE", GetSelectorBase);
    table.Add(187, "SETSELECTORBASE", SetSelectorBase);
    table.Add(188, "GETSELECTORLIMIT", GetSelectorLimit);
    table.Add(189, "SETSELECTORLIMIT", SetSelectorLimit);
    table.Add(196, "SELECTORACCESSRIGHTS", SelectorAccessRights);
    table.Add(206, "ALLOCSELECTORARRAY", AllocSelectorArray);
}

} // namespace neo3x
