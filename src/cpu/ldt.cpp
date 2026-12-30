// SPDX-License-Identifier: GPL-2.0-or-later
#include "cpu/ldt.h"
#include <asm/ldt.h>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>
#include <sys/syscall.h>
#include <unistd.h>
#include "cpu/memory.h"

namespace neo3x
{

namespace
{

constexpr int WriteLdt = 0x11; // modify_ldt: write, with the "present" and "useable" bits

bool Write(const user_desc &descriptor)
{
    return syscall(SYS_modify_ldt, WriteLdt, &descriptor, sizeof descriptor) == 0;
}

} // namespace

Ldt::~Ldt()
{
    for (unsigned slot = 0; slot < Slots; ++slot)
        if (slots[slot].used)
            Clear(slot);
}

unsigned Ldt::Allocate(unsigned count)
{
    unsigned run = 0;
    for (unsigned slot = FirstSlot; count && slot < Slots; ++slot)
    {
        run = slots[slot].used ? 0 : run + 1;
        if (run < count)
            continue;
        const unsigned first = slot + 1 - count;
        for (unsigned i = first; i <= slot; ++i)
        {
            slots[i] = {true, {}};
            slots[i].segment.present = false;
        }
        return first;
    }
    return 0;
}

bool Ldt::Set(unsigned slot, const Segment &segment, std::string &error)
{
    if (slot < FirstSlot || slot >= Slots)
    {
        error = "no such descriptor: " + std::to_string(slot);
        return false;
    }
    // Above 1 MB a limit counts pages, and its low 12 bits read as ones.
    const bool in_pages = segment.limit > 0xfffff;
    const uint32_t limit = in_pages ? segment.limit | 0xfff : segment.limit;
    // An address outside the guest's memory would open the host's to it. An
    // expand-down segment reaches from its limit up to 64 KB (4 GB if big).
    const uint64_t top = !segment.expand_down ? uint64_t(limit) + 1 : segment.big ? 1ull << 32 : 0x10000;
    if (segment.present && !GuestMemory::Contains(segment.base, top))
    {
        error = "segment outside the guest's memory";
        return false;
    }
    user_desc d = {};
    d.entry_number = slot;
    d.base_addr = uint32_t(GuestMemory::HostBase) + segment.base;
    d.limit_in_pages = in_pages;
    d.limit = in_pages ? limit >> 12 : limit;
    d.contents = segment.code ? MODIFY_LDT_CONTENTS_CODE
                              : segment.expand_down ? MODIFY_LDT_CONTENTS_STACK : MODIFY_LDT_CONTENTS_DATA;
    d.read_exec_only = segment.code ? !segment.readable : !segment.writable;
    d.seg_32bit = segment.big;
    d.seg_not_present = !segment.present;
    d.useable = 1;
    if (!Write(d))
    {
        error = std::string("Linux refused a segment for 16-bit code (modify_ldt): ") + std::strerror(errno);
        if (errno == ENOSYS)
            error += "; this kernel was built without CONFIG_MODIFY_LDT_SYSCALL";
        return false;
    }
    slots[slot] = {true, segment};
    slots[slot].segment.limit = limit;
    return true;
}

void Ldt::Clear(unsigned slot)
{
    if (slot < FirstSlot || slot >= Slots)
        return;
    user_desc empty = {}; // LDT_empty() of the kernel's headers
    empty.entry_number = slot;
    empty.read_exec_only = empty.seg_not_present = 1;
    Write(empty);
    slots[slot] = {};
}

const Segment *Ldt::Find(uint16_t selector) const
{
    const bool local = selector & 4;
    const Entry &entry = slots[Slot(selector)];
    return local && entry.used ? &entry.segment : nullptr;
}

uint8_t *Ldt::Pointer(uint16_t selector, uint32_t offset, uint32_t size) const
{
    const Segment *segment = Find(selector);
    if (!segment || !segment->present || !size)
        return nullptr;
    const uint64_t last = uint64_t(offset) + size - 1;
    const bool inside = segment->expand_down ? offset > segment->limit && last <= 0xffff : last <= segment->limit;
    return inside ? reinterpret_cast<uint8_t *>(GuestMemory::HostBase + segment->base + offset) : nullptr;
}

} // namespace neo3x
