// SPDX-License-Identifier: GPL-2.0-or-later
#include "kernel/global_heap.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "cpu/ldt.h"

namespace neo3x
{

namespace
{

constexpr uint32_t SegmentSize = 0x10000;

unsigned SelectorsFor(uint32_t size) { return size ? (size - 1) / SegmentSize + 1 : 1; }

} // namespace

// Calls use(start, end) for each free range, from low to high.
template <typename Use> void GlobalHeap::ForEachGap(bool low, Use use) const
{
    uint32_t at = low ? LowStart : HighStart;
    const uint32_t end = low ? LowEnd : HighEnd;
    for (auto next = placed.lower_bound(at); next != placed.end() && next->first < end; ++next)
    {
        if (next->first > at)
            use(at, next->first);
        at = next->first + next->second->size;
    }
    if (end > at)
        use(at, end);
}

uint32_t GlobalHeap::FindSpace(uint32_t size, bool low, bool from_top) const
{
    uint32_t found = 0;
    ForEachGap(low, [&](uint32_t start, uint32_t end) {
        if (end - start >= size && (from_top || !found))
            found = from_top ? end - size : start;
    });
    return found;
}

uint32_t GlobalHeap::MakeSpace(uint32_t size, bool low, bool from_top)
{
    if (move_always)
        Shuffle();
    if (uint32_t address = FindSpace(size, low, from_top))
        return address;
    if (low || size > HighEnd - HighStart)
        return 0;
    Compact(size, true);
    return FindSpace(size, low, from_top);
}

std::vector<GlobalHeap::Piece> GlobalHeap::Pieces() const
{
    std::vector<Piece> pieces;
    pieces.reserve(placed.size() * 2 + 2);
    for (const auto &[address, block] : placed)
        pieces.push_back({address, block->size, block});
    for (const bool low : {true, false})
        ForEachGap(low, [&](uint32_t start, uint32_t end) { pieces.push_back({start, end - start, nullptr}); });
    std::sort(pieces.begin(), pieces.end(), [](const Piece &a, const Piece &b) { return a.address < b.address; });
    pieces.push_back({HighEnd, 0, nullptr});
    return pieces;
}

uint32_t GlobalHeap::LargestFree() const
{
    uint32_t largest = 0;
    ForEachGap(false, [&](uint32_t start, uint32_t end) { largest = std::max(largest, end - start); });
    return largest;
}

uint32_t GlobalHeap::TotalFree() const
{
    uint32_t total = 0;
    ForEachGap(false, [&](uint32_t start, uint32_t end) { total += end - start; });
    return total;
}

GlobalHeap::Block *GlobalHeap::Find(uint16_t handle) const
{
    const auto found = blocks.find(uint16_t(handle | 7));
    return found == blocks.end() ? nullptr : found->second.get();
}

bool GlobalHeap::Describe(Block &block)
{
    Segment segment;
    segment.code = block.code;
    return Describe(block, segment);
}

bool GlobalHeap::Describe(Block &block, Segment segment)
{
    segment.present = block.size != 0;
    segment.base = segment.limit = 0;
    for (unsigned i = 0; i < block.selectors; ++i)
    {
        if (segment.present)
        {
            // On a 386 each selector reaches to the end of the block.
            segment.base = block.address + i * SegmentSize;
            segment.limit = block.size - i * SegmentSize - 1;
        }
        std::string error;
        if (!guest.ldt.Set(Ldt::Slot(block.selector) + i, segment, error))
            return false;
    }
    return true;
}

GlobalHeap::Block *GlobalHeap::Allocate(uint32_t size, unsigned flags, uint16_t owner, bool low)
{
    if (size > HighEnd)
        return nullptr;
    size = Rounded(size);
    auto block = std::make_unique<Block>();
    block->discardable = flags & Discardable;
    block->moveable = flags & (Moveable | Discardable);
    block->notify = flags & Notify;
    block->owner = owner;
    block->low = low;
    block->selectors = SelectorsFor(size);
    if (size && !(block->address = MakeSpace(size, low, block->discardable)))
        return nullptr;
    const unsigned slot = guest.ldt.Allocate(block->selectors);
    if (!slot)
        return nullptr;
    block->size = size;
    block->selector = Ldt::Selector(slot);
    Touch(*block);
    if (size)
        placed[block->address] = block.get();
    if (flags & ZeroInit)
        std::memset(Data(*block), 0, size);
    Block *const made = block.get();
    blocks[made->selector] = std::move(block);
    if (Describe(*made))
        return made;
    Free(*made);
    return nullptr;
}

GlobalHeap::Block *GlobalHeap::AllocateEmpty(uint32_t later, unsigned flags, uint16_t owner)
{
    Block *const block = Allocate(0, flags, owner);
    const unsigned needed = SelectorsFor(Rounded(later));
    if (!block || needed == 1)
        return block;
    if (ChangeSelectors(*block, needed) && Describe(*block))
        return block;
    Free(*block);
    return nullptr;
}
GlobalHeap::Block *GlobalHeap::AllocateCode(uint32_t size, unsigned flags, uint16_t owner)
{
    Block *block = Allocate(size, flags, owner);
    if (!block)
        return nullptr;
    block->code = true;
    if (block->discardable)
        block->kind = Block::DiscardableCode;
    Describe(*block);
    return block;
}

void GlobalHeap::Move(Block &block, uint32_t address)
{
    if (address == block.address)
        return;
    placed.erase(block.address);
    const uint32_t old = block.address;
    std::memmove(guest.memory.At(address), Data(block), block.size);
    block.address = address;
    if (move_always) // nothing useful stays where it was
        for (uint32_t at = old; at < old + block.size; ++at)
            if (at < address || at >= address + block.size)
                *guest.memory.At(at) = 0xcc;
    placed[address] = &block;
    // The rest of a descriptor may be the program's doing, such as data that it made code.
    for (unsigned i = 0; i < block.selectors; ++i)
        if (const unsigned slot = Ldt::Slot(block.selector) + i; const Segment *now = guest.ldt.Find(Ldt::Selector(slot)))
        {
            Segment segment = *now;
            segment.base = address + i * SegmentSize;
            std::string error;
            if (!guest.ldt.Set(slot, segment, error)) // its limit would end behind the guest's memory
            {
                Describe(block, segment);
                return;
            }
        }
}

// More selectors have to lie in a row: the handle changes. Fewer: the rest is given back.
bool GlobalHeap::ChangeSelectors(Block &block, unsigned count)
{
    const unsigned old = Ldt::Slot(block.selector);
    unsigned slot = old;
    if (count > block.selectors && !(slot = guest.ldt.Allocate(count)))
        return false;
    for (unsigned i = slot == old ? count : 0; i < block.selectors; ++i)
        guest.ldt.Clear(old + i);
    if (slot != old)
    {
        auto entry = blocks.extract(block.selector);
        block.selector = entry.key() = Ldt::Selector(slot);
        blocks.insert(std::move(entry));
    }
    block.selectors = count;
    return true;
}
bool GlobalHeap::Resize(Block &block, uint32_t size, bool zero, bool may_move)
{
    if (size > HighEnd)
        return false;
    size = Rounded(size);
    const uint32_t before = block.size;
    if (!size)
        return false;
    uint32_t address = block.address;
    if (!before)
        address = 0;
    else if (size > before)
    {
        const auto next = placed.upper_bound(address);
        const uint32_t end = next != placed.end() && next->first < (block.low ? LowEnd : HighEnd)
                                 ? next->first
                                 : (block.low ? LowEnd : HighEnd);
        if (end - address < size)
            address = 0;
    }
    if (!address)
    {
        if (before && !may_move)
            return false;
        // The block itself may move, or be thrown out, while space is made.
        const uint8_t locks = block.locks;
        block.locks = 1;
        address = MakeSpace(size, block.low, block.discardable);
        block.locks = locks;
        if (!address)
            return false;
    }
    Segment kind; // what the program made of it stays
    kind.code = block.code;
    if (const Segment *now = before ? guest.ldt.Find(block.selector) : nullptr)
        kind = *now;
    if (!ChangeSelectors(block, SelectorsFor(size)))
        return false;
    if (before)
        placed.erase(block.address);
    if (before && address != block.address)
        std::memmove(guest.memory.At(address), Data(block), std::min(size, before));
    block.address = address;
    block.size = size;
    placed[address] = &block;
    if (zero && size > before)
        std::memset(Data(block) + before, 0, size - before);
    return Describe(block, kind);
}

bool GlobalHeap::Discard(Block &block)
{
    if (!block.size)
        return true;
    if (!block.discardable || block.locks || block.page_locks)
        return false;
    if (block.notify && may_discard && !may_discard(block))
        return false;
    placed.erase(block.address);
    block.address = block.size = 0;
    return Describe(block); // it keeps all its selectors, and so its handle when it is filled again
}

void GlobalHeap::Free(Block &block)
{
    if (block.size)
        placed.erase(block.address);
    for (unsigned i = 0; i < block.selectors; ++i)
        guest.ldt.Clear(Ldt::Slot(block.selector) + i);
    blocks.erase(block.selector);
}

void GlobalHeap::FreeOwned(uint16_t owner)
{
    for (auto next = blocks.begin(); next != blocks.end();)
    {
        Block &block = *next->second;
        ++next;
        if (block.owner == owner)
            Free(block);
    }
}

bool GlobalHeap::DiscardOldest()
{
    std::vector<Block *> candidates;
    for (const auto &[selector, block] : blocks)
        if (block->size && block->discardable && !block->locks && !block->page_locks)
            candidates.push_back(block.get());
    std::sort(candidates.begin(), candidates.end(), [](Block *a, Block *b) { return a->used < b->used; });
    return std::any_of(candidates.begin(), candidates.end(), [&](Block *block) { return Discard(*block); });
}

void GlobalHeap::DiscardAll(bool code)
{
    std::vector<uint16_t> selectors;
    for (const auto &[selector, block] : blocks)
        if (block->discardable && (code || !block->code))
            selectors.push_back(selector);
    for (const uint16_t selector : selectors) // the owner's function may free some
        if (Block *block = Find(selector))
            Discard(*block);
}

uint32_t GlobalHeap::Compact(uint32_t wanted, bool throw_out)
{
    for (;;)
    {
        uint32_t at = HighStart;
        for (auto next = placed.lower_bound(HighStart); next != placed.end();)
        {
            Block &block = *next->second;
            ++next;
            if (!block.locks && !block.page_locks && block.moveable)
                Move(block, at);
            at = block.address + block.size;
        }
        if (LargestFree() >= wanted || !throw_out || !DiscardOldest())
            return LargestFree();
    }
}

// Packs the blocks to the low end and to the high end in turn.
void GlobalHeap::Shuffle()
{
    static bool down = false;
    down = !down;
    if (down)
    {
        Compact(0, false);
        return;
    }
    uint32_t end = HighEnd;
    for (auto next = placed.end(); next != placed.begin();)
    {
        Block &block = *(--next)->second;
        if (block.low)
            break;
        if (!block.locks && !block.page_locks && block.moveable)
        {
            const uint32_t address = end - block.size;
            Move(block, address);
            next = placed.find(address);
        }
        end = block.address;
    }
}

} // namespace neo3x
