// SPDX-License-Identifier: GPL-2.0-or-later
// INT 31h, the services of a DPMI host. Windows needs few of them here, but
// programs call them themselves: for selectors, memory and vectors, and to
// reach DOS and the BIOS in real mode, which neo3x does not have. What the
// original answers is in the program `dpmi`; docs/KERNEL.md says where it is
// not followed.
#include "kernel/dpmi.h"
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>
#include "cpu/bytes.h"
#include "cpu/ldt.h"
#include "cpu/memory.h"
#include "cpu/native_cpu.h"
#include "kernel/global_heap.h"
#include "kernel/kernel.h"
#include "kernel/selector.h"

namespace neo3x
{

namespace
{

// --- Selectors

constexpr uint32_t MostBytes = 0xfffff; // a higher limit counts pages

// Programs ask for all there could be, such as 4 GB from 0 on. They get what
// there is.
void EndWithMemory(Segment &segment)
{
    if (segment.expand_down || segment.base >= GuestMemory::Size)
        return;
    const uint32_t room = GuestMemory::Size - segment.base;
    const uint32_t most = room > MostBytes ? room / PageSize * PageSize : room;
    segment.limit = std::min(segment.limit, most - 1);
}

template <typename Change> bool ChangeSegment(Kernel &kernel, uint16_t selector, Change change)
{
    const Segment *const found = kernel.guest.ldt.Find(selector);
    if (!found)
        return false;
    Segment segment = *found;
    std::string error;
    if (!change(segment))
        return false;
    EndWithMemory(segment);
    return kernel.guest.ldt.Set(Ldt::Slot(selector), segment, error);
}

uint32_t LimitInUnits(const Segment &segment) { return segment.limit > MostBytes ? segment.limit / PageSize : segment.limit; }

// With all bits, as in a descriptor. Only ring 3, and no segments of the system
bool SetAllRights(Segment &segment, uint16_t value)
{
    constexpr unsigned Needed = rights::IsSegment | rights::Ring3;
    if ((value & Needed) != Needed)
        return false;
    const uint32_t units = LimitInUnits(segment);
    segment.limit = value & rights::InPages ? units * PageSize + PageSize - 1 : units;
    segment.present = value & rights::Present;
    SetRights(segment, value);
    return true;
}

// Eight bytes, as the processor has them
namespace descriptor
{
constexpr unsigned Limit = 0, Base = 2, BaseThirdByte = 4, Type = 5, LimitHighAndFlags = 6, BaseHighByte = 7, Size = 8;
}

void StoreDescriptor(uint8_t *at, const Segment &segment)
{
    const uint32_t limit = LimitInUnits(segment);
    const unsigned value = RightsOf(segment) | rights::Ring3 | rights::Used | (segment.present ? rights::Present : 0u);
    Store16(at + descriptor::Limit, uint16_t(limit));
    Store16(at + descriptor::Base, uint16_t(segment.base));
    at[descriptor::BaseThirdByte] = uint8_t(segment.base >> 16);
    at[descriptor::Type] = uint8_t(value);
    at[descriptor::LimitHighAndFlags] = uint8_t(value >> 8 | limit >> 16);
    at[descriptor::BaseHighByte] = uint8_t(segment.base >> 24);
}

bool LoadDescriptor(const uint8_t *at, Segment &segment)
{
    const unsigned high = at[descriptor::LimitHighAndFlags];
    segment.base = Load16(at + descriptor::Base) | uint32_t(at[descriptor::BaseThirdByte]) << 16 |
                   uint32_t(at[descriptor::BaseHighByte]) << 24;
    segment.limit = Load16(at + descriptor::Limit) | (high & 15) << 16;
    return SetAllRights(segment, uint16_t(at[descriptor::Type] | (high & 0xf0) << 8));
}

bool FreeSelector(Kernel &kernel, uint16_t selector)
{
    constexpr uint16_t NoSelector = 0xffff; // in the last slot
    // Those of memory that Windows gave are Windows' own. In Enhanced mode one that was freed before may be freed again.
    if (!kernel.guest.ldt.Find(selector))
        return kernel.enhanced && Ldt::Slot(selector) >= Ldt::FirstSlot && selector != NoSelector;
    if (kernel.heap.Find(selector))
        return false;
    kernel.guest.ldt.Clear(Ldt::Slot(selector));
    Registers &r = kernel.guest.cpu.registers;
    for (uint16_t *const one : {&r.ds, &r.es, &r.fs, &r.gs})
        if (Ldt::Slot(*one) == Ldt::Slot(selector))
            *one = 0;
    return true;
}

// --- Memory

// A limit of more than 1 MB counts pages.
bool IsWholePages(uint32_t limit) { return limit <= MostBytes || limit % PageSize == PageSize - 1; }

// The handle, twice, is the selector that KERNEL gives such a block. A program
// uses its own, for the address.
GlobalHeap::Block *FindMemory(const Kernel &kernel, uint32_t handle)
{
    GlobalHeap::Block *const block = handle >> 16 == (handle & 0xffff) ? kernel.heap.Find(uint16_t(handle)) : nullptr;
    return block && !block->moveable && block->owner == kernel.CurrentPsp() ? block : nullptr;
}

void TellMemory(Registers &r, const GlobalHeap::Block &block)
{
    Registers::Low(r.ebx, uint16_t(block.address >> 16));
    Registers::Low(r.ecx, uint16_t(block.address));
    Registers::Low(r.esi, block.selector);
    Registers::Low(r.edi, block.selector);
}

} // namespace

// Standard mode knows only some of the numbers. In Enhanced mode all are there but those that are for later.
void TellFreeMemory(const Kernel &kernel, uint8_t *at, unsigned count)
{
    constexpr uint32_t Unknown = 0xffffffff, AllPages = GuestMemory::Size / PageSize;
    const uint32_t largest = kernel.heap.LargestFree(), free_pages = kernel.heap.TotalFree() / PageSize, largest_pages = largest / PageSize;
    const uint32_t standard[] = {largest, Unknown, Unknown, Unknown, Unknown, free_pages, Unknown, free_pages, 0};
    const uint32_t enhanced[] = {
        largest_pages * PageSize, largest_pages, // which can be had,
        largest_pages,                           // and locked
        AllPages,                                // of addresses; those that are not locked; free ones
        AllPages, free_pages,
        AllPages,                                // of the PC
        free_pages, 0,                           // the swap file
    };
    for (unsigned i = 0; i < count; ++i)
        Store32(at + i * 4, i >= std::size(standard) ? Unknown : kernel.enhanced ? enhanced[i] : standard[i]);
}

// The registers for it are in a block of 50 bytes. Segments there are those of
// real mode, so nothing that takes a pointer can be served.
bool Kernel::RealModeInterrupt(unsigned number, uint8_t *block)
{
    constexpr unsigned FlagsPlace = 0x20, EsPlace = 0x22, CdRom = 0x15, Dos = 0x21, Multiplex = 0x2f, Keyboard = 0x16, KeyWaiting = 1, FunctionsOfDevice = 0x1684;
    static constexpr uint8_t without_pointers[] = {0x19, 0x2a, 0x2c, 0x30, 0x36}; // of DOS
    static constexpr uint8_t of_the_bios[] = {0x10, 0x11, 0x12, 0x15, 0x16, 0x1a, 0x33}; // and the mouse's: nobody is there
    Registers r = guest.cpu.registers;
    uint32_t *const places[] = {&r.edi, &r.esi, &r.ebp, nullptr, &r.ebx, &r.edx, &r.ecx, &r.eax};
    for (unsigned i = 0; i < std::size(places); ++i)
        if (places[i])
            *places[i] = Load32(block + i * 4);
    Registers::Low(r.eflags, uint16_t(Load16(block + FlagsPlace) & ~Registers::Carry));
    const auto is_one_of = [](const auto &list, unsigned value) {
        return std::find(std::begin(list), std::end(list), value) != std::end(list);
    };
    r.es = Load16(block + EsPlace);
    if (number == Multiplex && r.ax() >> 8 == CdRom)
        drivers->cd_rom.FromRealMode(r);
    else if (number == Multiplex && r.ax() != FunctionsOfDevice) // which would be for real mode
        DefaultInterrupt(number, r);
    else if (number == Dos && is_one_of(without_pointers, r.ax() >> 8))
        DosCall(r);
    else if (!is_one_of(of_the_bios, number))
        return false;
    if (number == Keyboard && r.ax() >> 8 == KeyWaiting)
        r.eflags |= Registers::Zero; // none
    for (unsigned i = 0; i < std::size(places); ++i)
        if (places[i])
            Store32(block + i * 4, *places[i]);
    Store16(block + FlagsPlace, uint16_t(r.eflags));
    return true;
}

bool Kernel::ServeDpmi(Registers &r)
{
    const uint16_t function = r.ax(), selector = r.bx();
    const uint32_t value = FarPointer(r.cx(), r.dx()); // of two registers, the high one first
    const uint32_t memory = FarPointer(uint16_t(r.esi), uint16_t(r.edi));
    const unsigned number = r.ebx & 0xff; // of an interrupt or a fault
    const auto tell = [&r](uint32_t result) {
        Registers::Low(r.ecx, uint16_t(result >> 16));
        Registers::Low(r.edx, uint16_t(result));
        return true;
    };
    const auto at_es_di = [&](uint32_t size) { return guest.At(FarPointer(r.es, uint16_t(r.edi)), size); };
    switch (function)
    {
    case 0x0000: // selectors, so many
        if (const uint16_t first = AllocSelectorArray(*this, r.cx()))
        {
            Registers::Low(r.eax, first);
            return true;
        }
        return false;
    case 0x0001:
        return FreeSelector(*this, selector);
    case 0x0002: // one for a segment of real mode, always the same
    {
        uint16_t &own = real_mode_segments[selector];
        if (!own)
        {
            Segment segment;
            segment.base = selector * 16u;
            segment.limit = 0xffff;
            own = NewSelector(segment);
        }
        Registers::Low(r.eax, own);
        return own;
    }
    case 0x0003: // from one selector to the next
        Registers::Low(r.eax, 8);
        return true;
    case 0x0006:
        if (const Segment *const segment = guest.ldt.Find(selector))
            return tell(segment->base);
        return false;
    case 0x0007:
        return ChangeSegment(*this, selector, [&](Segment &segment) {
            segment.base = value;
            return true;
        });
    case 0x0008:
        return (!enhanced || IsWholePages(value)) && ChangeSegment(*this, selector, [&](Segment &segment) {
            segment.limit = value;
            return true;
        });
    case 0x0009:
        return ChangeSegment(*this, selector, [&](Segment &segment) { return SetAllRights(segment, r.cx()); });
    case 0x000a: // code as data
        if (const Segment *const segment = guest.ldt.Find(selector))
        {
            Segment alias = *segment;
            alias.code = false;
            alias.writable = true;
            const uint16_t made = NewSelector(alias);
            if (made)
                Registers::Low(r.eax, made);
            return made;
        }
        return false;
    case 0x000b:
    {
        const Segment *const segment = guest.ldt.Find(selector);
        uint8_t *const place = segment ? at_es_di(descriptor::Size) : nullptr;
        if (place)
            StoreDescriptor(place, *segment);
        return place;
    }
    case 0x000c:
        if (const uint8_t *const place = at_es_di(descriptor::Size))
            return ChangeSegment(*this, selector, [&](Segment &segment) { return LoadDescriptor(place, segment); });
        return false;
    case 0x0200:
        return tell(real_mode_vectors[number]);
    case 0x0201:
        real_mode_vectors[number] = value;
        return true;
    case 0x0202: // functions for faults
        return number < fault_handlers.size() && tell(fault_handlers[number]);
    case 0x0203:
        if (number >= fault_handlers.size())
            return false;
        fault_handlers[number] = value;
        return true;
    case 0x0204:
        return tell(Vector(number));
    case 0x0205:
        SetVector(number, value);
        return true;
    case 0x0300:
    {
        constexpr unsigned RegistersSize = 50;
        uint8_t *const block = at_es_di(RegistersSize);
        if (block && RealModeInterrupt(number, block))
            return true;
        ReportMissingFunction("INT 31h (DPMI) function 0300h, for INT " + Hex(number) + " in real mode");
        return false;
    }
    case 0x0400: // version 0.90, a 486, and where the interrupts of the hardware begin
        Registers::Low(r.eax, 0x005a);
        Registers::Low(r.ebx, enhanced ? 0x0005 : 0x000a); // also for 32-bit programs, and with a swap file
        Registers::Low(r.ecx, uint16_t((r.cx() & 0xff00) | 4));
        Registers::Low(r.edx, 0x0870);
        return true;
    case 0x0500:
    {
        constexpr unsigned Count = 12;
        uint8_t *const place = at_es_di(Count * 4);
        if (place)
            TellFreeMemory(*this, place, Count);
        return place;
    }
    case 0x0501:
        if (enhanced && !FarPointer(selector, r.cx()))
            return false;
        if (const GlobalHeap::Block *const block = heap.Allocate(std::max(FarPointer(selector, r.cx()), 1u), 0, CurrentPsp()))
        {
            TellMemory(r, *block);
            return true;
        }
        return false;
    case 0x0502:
        if (GlobalHeap::Block *const block = FindMemory(*this, memory))
            return FreeForProgram(*block);
        return false;
    case 0x0503:
        if (GlobalHeap::Block *const block = FindMemory(*this, memory);
            block && heap.Resize(*block, std::max(FarPointer(selector, r.cx()), 1u), false))
        {
            TellMemory(r, *block);
            return true;
        }
        return false;
    case 0x0600: // memory is always there
    case 0x0601:
        return true;
    case 0x0604:
        Registers::Low(r.ebx, 0);
        Registers::Low(r.ecx, PageSize);
        return true;
    case 0x0702: // pages that are not needed soon, or no more: Linux sees to them
    case 0x0703:
        return enhanced;
    case 0x0900: // interrupts off, on, and are they: in Standard mode always on
    case 0x0901:
    case 0x0902:
        Registers::Low(r.eax, uint16_t((function & 0xff00) | (!enhanced || guest.cpu.interrupts_enabled)));
        if (enhanced && function != 0x0902)
            guest.cpu.interrupts_enabled = function == 0x0901;
        return true;
    case 0x0e00:
        if (!enhanced)
            break;
        Registers::Low(r.eax, 0x0034); // a 387, which programs use directly
        return true;
    default:
        break;
    }
    ReportMissingFunction("INT 31h (DPMI) function " + Hex(function));
    if (function == 0x0100) // memory below 1 MB for real mode: none
    {
        Registers::Low(r.eax, 0x0008);
        Registers::Low(r.ebx, 0);
    }
    else if (!enhanced) // where the original's DOS extender crashes
        Registers::Low(r.eax, 0x8001);
    return false;
}

void Kernel::DpmiCall(Registers &r)
{
    if (ServeDpmi(r))
        r.eflags &= ~Registers::Carry;
    else
        r.eflags |= Registers::Carry;
}

} // namespace neo3x
