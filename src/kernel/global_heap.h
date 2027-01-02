// SPDX-License-Identifier: GPL-2.0-or-later
// The global heap: blocks of guest memory with their selectors. KERNEL's
// Global functions, its modules' segments and its tasks all use it.
// The list of blocks is neo3x's own, outside the guest's memory; what
// programs may see of a block (handle, selector, limit) is as in KRNL386
// (docs/KERNEL.md, "The global heap").
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <vector>
#include "cpu/guest.h"
#include "cpu/ldt.h"

namespace neo3x
{

class GlobalHeap
{
  public:
    // GlobalAlloc's flags
    enum : unsigned
    {
        Moveable = 0x2,
        ZeroInit = 0x40,
        Modify = 0x80,
        Discardable = 0x100,
        Share = 0x2000,
        Notify = 0x4000,
    };

    struct Block
    {
        uint32_t address = 0, size = 0; // size 0: thrown out, or never filled
        uint16_t selector = 0;          // the first of its selectors
        unsigned selectors = 1;         // one for each 64 KB, also while it is empty
        uint16_t owner = 0;             // the PSP of a task, or a module
        bool moveable = false, discardable = false, notify = false;
        bool low = false;  // below 640 KB
        bool code = false; // a code segment
        // More bits for GlobalFlags' high byte
        static constexpr uint8_t DataSegment = 4, DiscardableCode = 8;
        uint8_t kind = 0;
        uint8_t locks = 0, page_locks = 0;
        uint64_t used = 0; // when it was last unlocked: the oldest goes first

        uint16_t Handle() const { return moveable ? uint16_t(selector & ~1) : selector; }
    };

    explicit GlobalHeap(Guest &owner) : guest(owner) {}

    // All return null or 0 when they fail. An allocation may move other blocks:
    // host addresses into guest memory do not survive one.
    Block *Allocate(uint32_t size, unsigned flags, uint16_t owner, bool low = false);
    // An empty one with the selectors for this size, so that it keeps its handle when it is filled
    Block *AllocateEmpty(uint32_t later, unsigned flags, uint16_t owner);
    Block *AllocateCode(uint32_t size, unsigned flags, uint16_t owner);
    // Another size; `may_move` false: only in place.
    bool Resize(Block &block, uint32_t size, bool zero, bool may_move = true);
    // Throws the contents out, unless it is locked or its owner refuses.
    bool Discard(Block &block);
    void Free(Block &block);
    void FreeOwned(uint16_t owner);

    // By handle or selector; not by the later selectors of a large block.
    Block *Find(uint16_t handle) const;
    uint8_t *Data(const Block &block) const { return guest.memory.At(block.address); }

    // Moves blocks together; returns the largest free space. With `throw_out`,
    // throws out unlocked discardable blocks until `wanted` bytes are free.
    uint32_t Compact(uint32_t wanted, bool throw_out);
    // Throws out every unlocked discardable block; those with code only if wanted
    void DiscardAll(bool code);
    uint32_t LargestFree() const;
    // All of it in the order of the addresses: blocks, free places, and the end
    // of the heap, which has neither a block nor a size
    struct Piece
    {
        uint32_t address = 0, size = 0;
        const Block *block = nullptr;
    };
    std::vector<Piece> Pieces() const;
    uint32_t TotalFree() const;
    void Touch(Block &block) { block.used = ++clock; }
    void MakeOldest(Block &block) { block.used = 0; }

    // Asked before a block with the Notify flag is thrown out.
    std::function<bool(Block &)> may_discard;
    // For tests: moves every block it can before each allocation and spoils the
    // old place, so that nothing gets by with an old address.
    bool move_always = false;

    // The size a block gets. A limit above 1 MB counts in units of 4 KB.
    static uint32_t Rounded(uint32_t size)
    {
        const uint32_t unit = size > 0x100000 ? 0x1000 : Granularity;
        return (size + unit - 1) & ~(unit - 1);
    }

  private:
    static constexpr uint32_t Granularity = 32;
    static constexpr uint32_t LowStart = 0x1000, LowEnd = 0xa0000;
    static constexpr uint32_t HighStart = 0x100000, HighEnd = GuestMemory::Size - 0x1000;

    uint32_t FindSpace(uint32_t size, bool low, bool from_top) const;
    uint32_t MakeSpace(uint32_t size, bool low, bool from_top);
    bool ChangeSelectors(Block &block, unsigned count);
    bool Describe(Block &block);                  // writes its descriptors,
    bool Describe(Block &block, Segment segment); // of this kind
    void Move(Block &block, uint32_t address);
    bool DiscardOldest();
    void Shuffle();
    template <typename Use> void ForEachGap(bool low, Use use) const;

    Guest &guest;
    std::map<uint16_t, std::unique_ptr<Block>> blocks; // by first selector
    std::map<uint32_t, Block *> placed;                // by address
    uint64_t clock = 0;
};

} // namespace neo3x
