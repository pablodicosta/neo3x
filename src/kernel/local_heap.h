// SPDX-License-Identifier: GPL-2.0-or-later
// The heap inside a data segment. Its description, blocks and handle table
// are in the segment itself, laid out as in KRNL386, because GDI, USER and
// programs read them (docs/KERNEL.md, "The local heap").
#pragma once
#include <cstdint>

namespace neo3x
{

class Kernel;

// One use of the heap of the segment `selector`. Cheap to make; not to be
// kept, because the segment may move when the heap grows.
class LocalHeap
{
  public:
    // LocalAlloc's flags
    enum : unsigned
    {
        Moveable = 0x2,
        ZeroInit = 0x40,
        Modify = 0x80,
        Discardable = 0xf00,
        Discarded = 0x4000,
    };
    // What a heap's LocalNotify function is told
    enum Message : uint16_t
    {
        OutOfMemory = 0,
        Moved = 1,
        Discarding = 2,
    };

    // `is_new`: Init makes it now, and what the segment has of an older one does not count
    LocalHeap(Kernel &owner, uint16_t data_segment, bool is_new = false);

    bool Exists() const { return info != 0; }
    bool Init(uint16_t start, uint16_t end);
    uint16_t Alloc(unsigned flags, uint16_t size);
    uint16_t ReAlloc(uint16_t handle, uint16_t size, unsigned flags);
    void Free(uint16_t handle);
    uint16_t Lock(uint16_t handle);
    uint16_t Unlock(uint16_t handle);
    uint16_t Size(uint16_t handle) const;
    uint16_t Flags(uint16_t handle) const;
    uint16_t Handle(uint16_t address) const;
    uint16_t Compact(uint16_t wanted);
    uint16_t Shrink(uint16_t size);
    uint32_t SetNotify(uint32_t function);
    // How many handles a new table gets; returns the old number. 0 only asks.
    uint16_t HandleDelta(uint16_t delta);
    uint16_t CountFree() const;
    uint16_t Total() const;
    // Of what the heap could become: the free part, and the whole in the high
    // word.
    uint32_t Spaces() const;
    // One of its blocks, for TOOLHELP; and how many there are, with the last one,
    // which only marks the end
    struct BlockInfo
    {
        uint16_t handle = 0, address = 0, size = 0, locks = 0;
        bool free = false, moveable = false;
        uint16_t next = 0; // the place of the next one
    };
    // By its place; 0 is the first. False for the last, and where none is.
    bool Tell(uint16_t block, BlockInfo &one) const;
    uint16_t BlockCount() const;
    // KERNEL's own LocalNotify function: a full heap gets a larger segment.
    uint16_t DefaultNotify(uint16_t message, uint16_t needed);

  private:
    uint16_t Word(unsigned at) const;
    void Set(unsigned at, unsigned value);
    void Refresh(bool is_new = false);

    // Blocks, by the address of their header
    unsigned Next(unsigned block) const { return Word(block + 2); }
    unsigned Previous(unsigned block) const { return Word(block) & ~3u; }
    unsigned Length(unsigned block) const { return Next(block) - block; }
    bool Busy(unsigned block) const { return Word(block) & 1; }
    bool IsMoveable(unsigned block) const { return (Word(block) & 3) == 3; }
    unsigned First() const { return first_block; }
    unsigned Last() const { return last_block; }
    void SetLast(unsigned block);

    // A program that writes past the end of a block damages the words above.
    // Whether those of a block are right: the blocks next to it say the same. If
    // not, it is reported, and nothing may be written there.
    bool Sound(unsigned block) const;
    // The free block after or before one; where that is damaged, the end
    unsigned NextFree(unsigned block) const;
    unsigned PreviousFree(unsigned block) const;

    bool IsHandle(uint16_t handle) const;
    bool IsFixed(uint16_t handle) const;
    unsigned BlockOf(uint16_t handle) const; // 0 for none, or thrown out
    void MakeFree(unsigned block);
    bool Unlink(unsigned block); // from the list of free blocks; not if that is damaged
    unsigned Split(unsigned block, unsigned length); // returns the second part
    void FreeRest(unsigned block, unsigned length);
    unsigned Take(unsigned length, bool top);        // a busy block or 0
    unsigned FindRoom(unsigned length, bool top);    // the same, after making room
    unsigned LargestFree() const;
    bool MayMove(unsigned block) const;
    void MoveUp();
    bool MoveInto(unsigned block, unsigned free, unsigned lowest);
    bool ThrowOut(uint16_t handle);
    uint16_t NewHandle();
    void FreeHandle(uint16_t handle);
    bool Grow(uint16_t needed);
    uint16_t Notify(uint16_t message, uint16_t handle, uint16_t argument);

    Kernel &kernel;
    uint16_t selector;
    uint8_t *base = nullptr;
    uint32_t size = 0;
    uint16_t info = 0;
    // The first and the last block, as the description has them; checked, so that
    // nothing is written elsewhere when a program has written over it.
    unsigned first_block = 0, last_block = 0;
};

// Whether KERNEL made a local heap in this segment
bool HasLocalHeap(const Kernel &kernel, uint16_t selector);

} // namespace neo3x
