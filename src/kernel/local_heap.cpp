// SPDX-License-Identifier: GPL-2.0-or-later
#include "kernel/local_heap.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include "cpu/bytes.h"
#include "cpu/ldt.h"
#include "cpu/native_cpu.h"
#include "kernel/global_heap.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

constexpr unsigned HeapWord = 6; // of the data segment: the description's address
constexpr unsigned LowestStart = 0x0c; // behind KERNEL's words of that segment

// The description
constexpr unsigned Count = 4, FirstBlock = 6, LastBlock = 10, Compacting = 0x0e, HandleTable = 0x14,
                   FreeHandles = 0x16, HandlesPerTable = 0x18, NotifyFunction = 0x1e, Extra = 0x24, Smallest = 0x26,
                   Mark = 0x28, DescriptionSize = 0x2a;
constexpr unsigned HeapMark = 0x484c; // "LH"
constexpr unsigned HandlesInTable = 0x20, ExtraRoom = 0x200, GrowthMargin = 0x18;

// A block: previous | flags, next; of a free one also its length and the
// free ones before and after it; of a moveable one its handle.
constexpr unsigned BusyBit = 1, MoveableBit = 2;
constexpr unsigned FixedHeader = 4, MoveableHeader = 6, FreeHeader = 10;
constexpr unsigned FreeLength = 4, FreeBefore = 6, FreeAfter = 8;
constexpr unsigned SmallestBlock = 12, SmallestRest = 0x14;
constexpr unsigned FirstLength = 12, DescriptionLength = 0x30;

// An entry of the handle table: address, flags, lock count
constexpr unsigned HandleFlags = 2, HandleLocks = 3, EntrySize = 4;
constexpr unsigned EntryDiscarded = 0x40, EntryLevels = 0x0f, FreeEntry = 0xffff;

constexpr unsigned Up4(unsigned value) { return (value + 3) & ~3u; }
constexpr unsigned LengthFor(unsigned size, unsigned header) { return std::max(SmallestBlock, Up4(size + header)); }

} // namespace

bool HasLocalHeap(const Kernel &kernel, uint16_t selector)
{
    const auto word = [&](unsigned at) {
        const uint8_t *const place = kernel.guest.At(FarPointer(selector, uint16_t(at)), 2);
        return place ? Load16(place) : uint16_t(0);
    };
    const uint16_t info = word(HeapWord);
    return info && word(info + Mark) == HeapMark;
}

LocalHeap::LocalHeap(Kernel &owner, uint16_t data_segment, bool is_new) : kernel(owner), selector(data_segment)
{
    Refresh(is_new);
}

void LocalHeap::Refresh(bool is_new)
{
    const Segment *segment = kernel.guest.ldt.Find(selector);
    base = kernel.guest.ldt.Pointer(selector, 0, 1);
    size = base ? std::min<uint32_t>(segment->limit, 0xffff) + 1 : 0;
    info = !is_new && size > HeapWord + 1 ? Word(HeapWord) : uint16_t(0);
    if (info && (info + DescriptionSize > size || Word(info + Mark) != HeapMark))
        info = 0;
    if (!info)
        return;
    first_block = Word(info + FirstBlock);
    last_block = Word(info + LastBlock);
    if (First() >= LowestStart && First() < info && info < Last() && Last() + FreeHeader <= size && !((First() | Last()) & 3))
        return;
    kernel.ReportDamage(selector, "local heap", info + FirstBlock);
    info = 0; // as if there was none
}

void LocalHeap::SetLast(unsigned block)
{
    last_block = block;
    Set(info + LastBlock, block);
}

// The words of a damaged heap may point anywhere; outside the segment there
// is nothing to read.
uint16_t LocalHeap::Word(unsigned at) const { return at < size && at + 2 <= size ? Load16(base + at) : uint16_t(0); }

void LocalHeap::Set(unsigned at, unsigned value)
{
    if (at >= LowestStart && at < size && at + 2 <= size)
        Store16(base + at, value);
}

bool LocalHeap::Sound(unsigned block) const
{
    const unsigned next = Next(block), previous = Previous(block);
    if (block > First() && previous >= First() && previous < block && next > block && next <= Last() && Next(previous) == block &&
        Previous(next) == block)
        return true;
    kernel.ReportDamage(selector, "local heap", block);
    return false;
}

// Always in one direction, so that no damage leads round for ever.
unsigned LocalHeap::NextFree(unsigned block) const
{
    const unsigned next = Word(block + FreeAfter);
    if (next > block && next <= Last())
        return next;
    kernel.ReportDamage(selector, "local heap", block);
    return Last();
}

unsigned LocalHeap::PreviousFree(unsigned block) const
{
    const unsigned previous = Word(block + FreeBefore);
    if (previous < block && previous >= First())
        return previous;
    kernel.ReportDamage(selector, "local heap", block);
    return First();
}

bool LocalHeap::Init(uint16_t start, uint16_t end)
{
    if (!base)
        return false;
    unsigned from = start, to = end;
    if (!from)
    {
        from = size - 1 - std::min<unsigned>(end, size - 1);
        to = size;
    }
    const unsigned first = std::max(Up4(from), LowestStart), description = first + FirstLength, free = description + DescriptionLength,
                   last = (to - FreeHeader) & ~3u;
    if (to < FreeHeader || to > size || last < free + SmallestBlock)
        return false;
    kernel.damaged.erase({selector, "local heap"});
    std::memset(base + first, 0, free - first + FreeHeader);
    std::memset(base + last, 0, FreeHeader);
    info = uint16_t(description + FixedHeader);
    Set(first, first | BusyBit);
    Set(first + 2, description);
    Set(first + FreeBefore, first);
    Set(first + FreeAfter, free);
    Set(description, first | BusyBit);
    Set(description + 2, free);
    Set(free, description);
    Set(free + 2, last);
    Set(free + FreeLength, last - free);
    Set(free + FreeBefore, first);
    Set(free + FreeAfter, last);
    Set(last, free | BusyBit);
    Set(last + 2, last);
    Set(last + FreeBefore, free);
    Set(last + FreeAfter, last);
    Set(info + Count, 4);
    first_block = first;
    Set(info + FirstBlock, first);
    SetLast(last);
    Set(info + HandlesPerTable, HandlesInTable);
    const uint32_t notify = kernel.DefaultLocalNotify();
    Store32(base + info + NotifyFunction, notify);
    Set(info + Extra, ExtraRoom);
    Set(info + Smallest, last + FreeHeader - first);
    Set(info + Mark, HeapMark);
    Store16(base + HeapWord, info);
    return true;
}

// Marks a block free and joins it with free neighbours. Where the heap is
// damaged, it stays as it is, and nobody gets it any more.
void LocalHeap::MakeFree(unsigned block)
{
    if (!Sound(block))
        return;
    const auto join = [&](unsigned first, unsigned second) {
        Set(first, Previous(first) | BusyBit);
        Set(first + 2, Next(second));
        Set(Next(second), first | (Word(Next(second)) & 3u));
        Set(info + Count, Word(info + Count) - 1u);
    };
    if (const unsigned next = Next(block); !Busy(next) && Sound(next) && Unlink(next))
        join(block, next);
    if (const unsigned previous = Previous(block); !Busy(previous) && Sound(previous) && Unlink(previous))
    {
        join(previous, block);
        block = previous;
    }
    unsigned after = First();
    do
        after = NextFree(after);
    while (after < block && after != Last());
    const unsigned before = PreviousFree(after);
    if (before >= block || Word(before + FreeAfter) != after)
        return kernel.ReportDamage(selector, "local heap", before);
    Set(block, Previous(block));
    Set(block + FreeLength, Length(block));
    Set(block + FreeBefore, before);
    Set(block + FreeAfter, after);
    Set(before + FreeAfter, block);
    Set(after + FreeBefore, block);
}

bool LocalHeap::Unlink(unsigned block)
{
    const unsigned before = Word(block + FreeBefore), after = Word(block + FreeAfter);
    if (before >= block || after <= block || Word(before + FreeAfter) != block || Word(after + FreeBefore) != block)
    {
        kernel.ReportDamage(selector, "local heap", block);
        return false;
    }
    Set(before + FreeAfter, after);
    Set(after + FreeBefore, before);
    return true;
}

// Cuts a busy block in two busy ones; returns the second.
unsigned LocalHeap::Split(unsigned block, unsigned length)
{
    const unsigned rest = block + length, next = Next(block);
    Set(rest, block | BusyBit);
    Set(rest + 2, next);
    Set(next, rest | (Word(next) & 3u));
    Set(block + 2, rest);
    Set(info + Count, Word(info + Count) + 1u);
    return rest;
}

// Frees what a busy block has more than `length`, if it is worth a block.
void LocalHeap::FreeRest(unsigned block, unsigned length)
{
    if (Length(block) >= length + SmallestRest)
        MakeFree(Split(block, length));
}

// Fixed blocks come from the lowest free block that is large enough,
// moveable ones from the end of the highest.
unsigned LocalHeap::Take(unsigned length, bool top)
{
    const unsigned end = top ? First() : Last();
    unsigned block = top ? Last() : First();
    do
        block = top ? PreviousFree(block) : NextFree(block);
    while (block != end && Length(block) < length);
    if (block == end || !Sound(block) || !Unlink(block))
        return 0;
    Set(block, Previous(block) | BusyBit);
    if (!top)
    {
        FreeRest(block, length);
        return block;
    }
    if (Length(block) < length + SmallestRest)
        return block;
    const unsigned rest = Split(block, Length(block) - length);
    MakeFree(block);
    return rest;
}

unsigned LocalHeap::FindRoom(unsigned length, bool top)
{
    if (const unsigned block = Take(length, top))
        return block;
    if (Word(info + 2)) // frozen
        return 0;
    Compact(uint16_t(std::min(length, 0xffffu)));
    if (const unsigned block = Take(length, top))
        return block;
    if (length > 0xffff || !Notify(OutOfMemory, uint16_t(LargestFree()), uint16_t(length)))
        return 0;
    return Take(length, top);
}

unsigned LocalHeap::LargestFree() const
{
    unsigned largest = 0;
    for (unsigned block = NextFree(First()); block != Last(); block = NextFree(block))
        largest = std::max(largest, Length(block));
    return largest;
}

bool LocalHeap::IsHandle(uint16_t handle) const
{
    if ((handle & 3) != 2 || handle <= First() || handle >= Last())
        return false;
    const unsigned address = Word(handle);
    if (address)
        return (address & 3) == 2 && Word(address - 2) == handle && IsMoveable(address - MoveableHeader);
    return Word(handle + HandleFlags) & EntryDiscarded;
}

bool LocalHeap::IsFixed(uint16_t handle) const
{
    if (handle & 3 || handle < First() + FixedHeader || handle > Last())
        return false;
    const unsigned block = handle - FixedHeader;
    return (Word(block) & 3) == BusyBit && Next(Previous(block)) == block && Previous(Next(block)) == block;
}

unsigned LocalHeap::BlockOf(uint16_t handle) const
{
    if (IsHandle(handle))
        return Word(handle) ? Word(handle) - MoveableHeader : 0;
    return IsFixed(handle) ? handle - FixedHeader : 0;
}

uint16_t LocalHeap::NewHandle()
{
    if (!Word(info + FreeHandles))
    {
        // A table: how many, the entries, the table before it
        const unsigned count = Word(info + HandlesPerTable), bytes = 2 + count * EntrySize + 2;
        const unsigned block = FindRoom(LengthFor(bytes, FixedHeader), false);
        if (!block)
            return 0;
        const unsigned table = block + FixedHeader, entries = table + 2;
        Set(table, count);
        for (unsigned i = 0; i < count; ++i)
        {
            Set(entries + i * EntrySize, i + 1 < count ? entries + (i + 1) * EntrySize : 0);
            Set(entries + i * EntrySize + 2, FreeEntry);
        }
        Set(entries + count * EntrySize, Word(info + HandleTable));
        Set(info + HandleTable, table);
        Set(info + FreeHandles, entries);
    }
    const uint16_t handle = Word(info + FreeHandles);
    if ((handle & 3) != 2 || handle <= First() || handle >= Last() || Word(handle + 2u) != FreeEntry)
    {
        kernel.ReportDamage(selector, "local heap", handle);
        return 0;
    }
    Set(info + FreeHandles, Word(handle));
    Set(handle, 0);
    Set(handle + 2, 0);
    return handle;
}

void LocalHeap::FreeHandle(uint16_t handle)
{
    Set(handle, Word(info + FreeHandles));
    Set(handle + 2, FreeEntry);
    Set(info + FreeHandles, handle);
}

uint16_t LocalHeap::Alloc(unsigned flags, uint16_t bytes)
{
    if (!Exists())
        return 0;
    if (!(flags & Moveable))
    {
        const unsigned block = bytes ? FindRoom(LengthFor(bytes, FixedHeader), false) : 0;
        if (!block)
            return 0;
        const unsigned data = block + FixedHeader;
        if (flags & ZeroInit)
            std::memset(base + data, 0, Length(block) - FixedHeader);
        return uint16_t(data);
    }
    const uint16_t handle = NewHandle();
    if (!handle)
        return 0;
    Set(handle + HandleFlags, (flags & Discardable) >> 8);
    if (!bytes)
    {
        base[handle + HandleFlags] |= EntryDiscarded;
        return handle;
    }
    const unsigned block = FindRoom(LengthFor(bytes, MoveableHeader), true);
    if (!block)
    {
        FreeHandle(handle);
        return 0;
    }
    Set(block, Word(block) | MoveableBit);
    Set(block + FixedHeader, handle);
    Set(handle, block + MoveableHeader);
    if (flags & ZeroInit)
        std::memset(base + block + MoveableHeader, 0, Length(block) - MoveableHeader);
    return handle;
}

// If it is not locked and the program's function agrees
bool LocalHeap::ThrowOut(uint16_t handle)
{
    const unsigned block = BlockOf(handle);
    if (!block)
        return true;
    if (base[handle + HandleLocks] || !Notify(Discarding, handle, 0))
        return false;
    MakeFree(BlockOf(handle));
    Set(handle, 0);
    base[handle + HandleFlags] |= EntryDiscarded;
    return true;
}

uint16_t LocalHeap::ReAlloc(uint16_t handle, uint16_t bytes, unsigned flags)
{
    if (!Exists())
        return 0;
    const bool moveable = IsHandle(handle);
    if (!moveable && !IsFixed(handle))
        return 0;
    if (flags & Modify)
    {
        if (moveable)
            base[handle + HandleFlags] =
                uint8_t((base[handle + HandleFlags] & ~EntryLevels) | (flags & Discardable) >> 8);
        return handle;
    }
    if (!bytes)
    {
        if (!(flags & Moveable))
            return 0;
        if (moveable)
            return ThrowOut(handle) ? handle : 0;
        Free(handle);
        return 0;
    }
    const unsigned header = moveable ? MoveableHeader : FixedHeader, length = LengthFor(bytes, header);
    unsigned block = BlockOf(handle);
    if (block && !Sound(block))
        return 0;
    const unsigned before = block ? Length(block) : header;
    const auto clear = [&] {
        if (flags & ZeroInit && Length(block) > before)
            std::memset(base + block + before, 0, Length(block) - before);
    };
    if (block && length > before && !Busy(Next(block)) && before + Length(Next(block)) >= length && Sound(Next(block)) &&
        Unlink(Next(block)))
    {
        // The free block behind it
        const unsigned next = Next(block);
        Set(block + 2, Next(next));
        Set(Next(next), block | (Word(Next(next)) & 3u));
        Set(info + Count, Word(info + Count) - 1u);
    }
    if (block && length <= Length(block))
    {
        FreeRest(block, length);
        clear();
        return handle;
    }
    if (block && !moveable && !(flags & Moveable))
        return 0;
    const unsigned to = FindRoom(length, moveable);
    if (!to)
        return 0;
    // Making room may have moved it.
    const unsigned from = BlockOf(handle);
    if (from)
        std::memcpy(base + to + header, base + from + header, before - header);
    if (from)
        MakeFree(from);
    block = to;
    if (!moveable)
    {
        clear();
        return uint16_t(to + FixedHeader);
    }
    Set(to, Word(to) | MoveableBit);
    Set(to + FixedHeader, handle);
    Set(handle, to + MoveableHeader);
    base[handle + HandleFlags] &= uint8_t(~EntryDiscarded);
    clear();
    return handle;
}

void LocalHeap::Free(uint16_t handle)
{
    if (!Exists())
        return;
    const bool moveable = IsHandle(handle);
    if (const unsigned block = BlockOf(handle))
        MakeFree(block);
    if (moveable)
        FreeHandle(handle);
}

uint16_t LocalHeap::Lock(uint16_t handle)
{
    if (!Exists() || !IsHandle(handle))
        return Exists() && IsFixed(handle) ? handle : 0;
    if (Word(handle) && base[handle + HandleLocks] != 0xff)
        ++base[handle + HandleLocks];
    return Word(handle);
}

uint16_t LocalHeap::Unlock(uint16_t handle)
{
    if (!Exists() || !IsHandle(handle))
        return 0;
    uint8_t &locks = base[handle + HandleLocks];
    if (locks && locks != 0xff)
        --locks;
    return locks;
}

uint16_t LocalHeap::Size(uint16_t handle) const
{
    const unsigned block = Exists() ? BlockOf(handle) : 0;
    return block ? uint16_t(Length(block) - (IsMoveable(block) ? MoveableHeader : FixedHeader)) : 0;
}

uint16_t LocalHeap::Flags(uint16_t handle) const
{
    return Exists() && IsHandle(handle) ? uint16_t(base[handle + HandleFlags] << 8 | base[handle + HandleLocks]) : 0;
}

uint16_t LocalHeap::Handle(uint16_t address) const
{
    if (!Exists())
        return 0;
    if ((address & 3) == 2)
    {
        const uint16_t handle = Word(address - 2u);
        return IsHandle(handle) && Word(handle) == address ? handle : 0;
    }
    return IsFixed(address) ? address : 0;
}

// Moves a moveable block to the end of the highest free block that holds it,
// from `free` down to above `lowest`.
bool LocalHeap::MoveInto(unsigned block, unsigned free, unsigned lowest)
{
    const unsigned length = Length(block);
    while (free > lowest && Length(free) < length)
        free = PreviousFree(free);
    if (free <= lowest || !Sound(free) || !Unlink(free))
        return false;
    const uint16_t handle = Word(block + FixedHeader), old = Word(handle);
    Set(free, Previous(free) | BusyBit);
    unsigned to = free;
    if (Length(free) >= length + SmallestRest)
    {
        to = Split(free, Length(free) - length);
        MakeFree(free);
    }
    std::memcpy(base + to + FixedHeader, base + block + FixedHeader, length - FixedHeader);
    Set(to, Word(to) | MoveableBit);
    Set(handle, to + MoveableHeader);
    MakeFree(block);
    Notify(Moved, handle, old);
    return true;
}

// It has a handle, which says the same, and is not locked.
bool LocalHeap::MayMove(unsigned block) const
{
    const uint16_t handle = Word(block + FixedHeader);
    return IsMoveable(block) && BlockOf(handle) == block && !base[handle + HandleLocks];
}

void LocalHeap::MoveUp()
{
    for (unsigned block = Previous(Last()); block > First() && Sound(block); block = Previous(block))
    {
        if (!MayMove(block))
            continue;
        const unsigned free = Next(block);
        if (Busy(free))
        {
            const unsigned above = Next(block);
            if (MoveInto(block, Word(Last() + FreeBefore), block))
                block = above;
            continue;
        }
        if (!Sound(free) || !Unlink(free))
            return;
        // Into the free block right above: it goes below instead.
        const unsigned length = Length(block), end = Next(free), previous = Previous(block), to = end - length;
        const uint16_t handle = Word(block + FixedHeader), old = Word(handle);
        std::memmove(base + to, base + block, length);
        Set(to + 2, end);
        Set(end, to | (Word(end) & 3u));
        Set(block, previous | BusyBit);
        Set(block + 2, to);
        Set(to, block | BusyBit | MoveableBit);
        Set(handle, to + MoveableHeader);
        MakeFree(block);
        Notify(Moved, handle, old);
        block = to;
    }
}

uint16_t LocalHeap::Compact(uint16_t wanted)
{
    if (!Exists() || Word(info + 2))
        return 0;
    Set(info + Compacting, 0x1000);
    MoveUp();
    if (LargestFree() < wanted)
    {
        Set(info + Compacting, 0x00ff);
        for (unsigned block = Next(First()); block != Last() && Sound(block); block = Next(block))
        {
            const uint16_t handle = IsMoveable(block) ? Word(block + FixedHeader) : uint16_t(0);
            const unsigned previous = Previous(block);
            if (handle && BlockOf(handle) == block && base[handle + HandleFlags] & EntryLevels && ThrowOut(handle))
                block = previous;
        }
        MoveUp();
    }
    const unsigned largest = LargestFree();
    return uint16_t(largest ? largest - MoveableHeader : 0);
}

bool LocalHeap::Grow(uint16_t needed)
{
    GlobalHeap::Block *segment = kernel.heap.Find(selector);
    // It stays as it is if even 64 KB would not be enough.
    if (!segment || segment->size + needed > 0x10000)
        return false;
    if (const unsigned before = PreviousFree(Last()); Word(before + FreeAfter) != Last())
    {
        kernel.ReportDamage(selector, "local heap", before);
        return false;
    }
    const uint32_t wanted = segment->size + needed + Word(info + Extra) + GrowthMargin;
    const uint32_t new_size = std::min(GlobalHeap::Rounded(wanted), 0x10000u);
    if (new_size <= size || !kernel.heap.Resize(*segment, new_size, false))
        return false;
    Refresh();
    const unsigned old = Last(), last = (size - FreeHeader) & ~3u;
    const unsigned before = Word(old + FreeBefore);
    Set(last, old | BusyBit);
    Set(last + 2, last);
    Set(last + FreeBefore, before);
    Set(last + FreeAfter, last);
    Set(before + FreeAfter, last);
    Set(old + 2, last);
    SetLast(last);
    Set(info + Count, Word(info + Count) + 1u);
    MakeFree(old);
    return true;
}

uint16_t LocalHeap::DefaultNotify(uint16_t message, uint16_t needed)
{
    return message != OutOfMemory || (Exists() && Grow(needed));
}

uint16_t LocalHeap::Notify(uint16_t message, uint16_t handle, uint16_t argument)
{
    const uint32_t function = Load32(base + info + NotifyFunction);
    if (!function || function == kernel.DefaultLocalNotify())
        return DefaultNotify(message, argument);
    Registers entry = kernel.guest.cpu.registers;
    entry.ds = selector;
    Registers::Low(entry.edi, info);
    Registers::Low(entry.ecx, argument);
    const auto result = uint16_t(kernel.CallGuest(function, entry, {message, handle, argument}));
    Refresh();
    return result;
}

// Gives the end of the heap back to the global heap.
uint16_t LocalHeap::Shrink(uint16_t wanted)
{
    if (!Exists())
        return 0;
    const unsigned first = First(), smallest = std::max(Word(info + Smallest), wanted);
    for (;;)
    {
        const unsigned block = Previous(Last());
        if (!Sound(block))
            break;
        if (!Busy(block))
        {
            // Cut the free block at the end, or a part of it.
            const unsigned last = std::max(block, Up4(first + smallest - std::min(smallest, FreeHeader)));
            if (last >= Last() || (last != block && last < block + SmallestBlock))
                break;
            const unsigned before = Word(block + FreeBefore), previous = last == block ? Previous(block) : block;
            if (last == block && (before >= block || Word(before + FreeAfter) != block))
                break;
            if (last == block)
                Set(info + Count, Word(info + Count) - 1u);
            else
                Set(block + FreeLength, last - block);
            Set(last, previous | BusyBit);
            Set(last + 2, last);
            Set(last + FreeAfter, last);
            Set(last + FreeBefore, last == block ? before : block);
            Set((last == block ? before : block) + FreeAfter, last);
            Set(previous + 2, last);
            SetLast(last);
            if (last != block)
                break;
            continue;
        }
        // Move the last block down, if it can be not just a little.
        const unsigned free = Word(Last() + FreeBefore), further = free == Previous(block) ? Word(free + FreeBefore) : free;
        if (!MayMove(block) || (!MoveInto(block, further, first) && !MoveInto(block, free, first)))
            break;
    }
    if (GlobalHeap::Block *segment = kernel.heap.Find(selector))
        kernel.heap.Resize(*segment, Last() + FreeHeader, false);
    Refresh();
    return uint16_t(Last() + FreeHeader - first);
}

uint32_t LocalHeap::SetNotify(uint32_t function)
{
    if (!Exists())
        return 0;
    const uint32_t old = Load32(base + info + NotifyFunction);
    Store32(base + info + NotifyFunction, function);
    return old;
}

uint16_t LocalHeap::HandleDelta(uint16_t delta)
{
    const uint16_t old = Exists() ? Word(info + HandlesPerTable) : uint16_t(0);
    if (old && delta)
        Set(info + HandlesPerTable, delta);
    return old;
}

uint16_t LocalHeap::CountFree() const
{
    unsigned total = 0;
    if (Exists())
        for (unsigned block = NextFree(First()); block != Last(); block = NextFree(block))
            total += Length(block) - FreeHeader;
    return uint16_t(total);
}

uint16_t LocalHeap::Total() const { return Exists() ? uint16_t(Last() - First()) : 0; }

uint32_t LocalHeap::Spaces() const
{
    if (!Exists())
        return 0;
    return FarPointer(uint16_t(0xffff - info), CountFree() + (0x10000 - size));
}

bool LocalHeap::Tell(uint16_t block, BlockInfo &one) const
{
    unsigned at = info ? First() : 0;
    while (at && at < Last() && at != block && block)
        at = Next(at) > at ? Next(at) : 0;
    if (!at || at >= Last() || Next(at) <= at || Next(at) > Last())
        return false;
    one.free = !Busy(at);
    one.moveable = IsMoveable(at);
    one.address = uint16_t(at + (one.moveable ? MoveableHeader : FixedHeader));
    one.next = uint16_t(Next(at));
    one.size = uint16_t(one.next - one.address);
    one.handle = one.free ? uint16_t(0) : one.moveable ? Word(at + FixedHeader) : one.address;
    one.locks = one.moveable ? uint16_t(Word(one.handle + HandleFlags) >> 8) : uint16_t(0);
    return true;
}

uint16_t LocalHeap::BlockCount() const { return info ? Word(info + Count) : uint16_t(0); }

} // namespace neo3x
