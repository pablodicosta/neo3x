// SPDX-License-Identifier: GPL-2.0-or-later
// The segments of the guest: the local descriptor table of this process, set
// through modify_ldt, and neo3x's own copy of it for reading.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace neo3x
{

struct Segment
{
    uint32_t base = 0;  // guest linear
    uint32_t limit = 0; // the last valid offset (of an expand-down segment: the last invalid one)
    bool code = false;
    bool writable = true;    // data only
    bool readable = true;    // code only
    bool expand_down = false; // data only
    bool big = false;        // 32-bit default size
    bool present = true;
};

class Ldt
{
  public:
    static constexpr unsigned Slots = 8192;
    // Slots below stay unused, so that small numbers used as selectors fault.
    static constexpr unsigned FirstSlot = 16;

    Ldt() : slots(Slots) {}
    Ldt(const Ldt &) = delete;
    Ldt &operator=(const Ldt &) = delete;
    ~Ldt();

    static uint16_t Selector(unsigned slot) { return uint16_t(slot << 3 | 7); }
    static unsigned Slot(uint16_t selector) { return selector >> 3; }

    // Takes `count` free slots in a row and returns the first, or 0. Until Set
    // gives a slot its segment, loading its selector is a #GP.
    unsigned Allocate(unsigned count = 1);
    bool Set(unsigned slot, const Segment &segment, std::string &error);
    void Clear(unsigned slot);

    // The segment of a selector; null when it names none.
    const Segment *Find(uint16_t selector) const;
    // Host address of `size` bytes at selector:offset; null when the segment
    // is missing or not present, or the bytes are not all inside it.
    uint8_t *Pointer(uint16_t selector, uint32_t offset, uint32_t size) const;

  private:
    struct Entry
    {
        bool used = false;
        Segment segment;
    };
    std::vector<Entry> slots;
};

} // namespace neo3x
