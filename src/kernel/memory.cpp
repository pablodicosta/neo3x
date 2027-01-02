// SPDX-License-Identifier: GPL-2.0-or-later
// KERNEL's functions for the global heap, and for the local heap of the
// caller's data segment.
#include <algorithm>
#include <cstdint>
#include "cpu/bytes.h"
#include "cpu/memory.h"
#include "cpu/native_cpu.h"
#include "kernel/dpmi.h"
#include "kernel/exports.h"
#include "kernel/global_heap.h"
#include "kernel/kernel.h"
#include "kernel/local_heap.h"
#include "kernel/module.h"

namespace neo3x
{

namespace
{

constexpr uint32_t LargestBlock = 0xff0000; // 16 MB less 64 KB
constexpr uint32_t ArenaSize = 0x30; // what KRNL386 keeps of the largest free block for itself

Registers &Caller(Kernel &kernel) { return kernel.guest.cpu.registers; }

// Whose memory a new block is: the task's, or, shared, that of the module
// whose code asks.
uint16_t NewOwner(const Kernel &kernel, unsigned flags)
{
    const Module *module = flags & GlobalHeap::Share ? kernel.ModuleOf(kernel.guest.cpu.registers.cs) : nullptr;
    return module ? module->handle : kernel.CurrentPsp();
}

uint16_t GlobalAlloc(Kernel &kernel, uint16_t flags, uint32_t size)
{
    // A program gets a moveable block whatever it asks for; a library can have
    // a fixed one.
    const Module *module = kernel.ModuleOf(kernel.guest.cpu.registers.cs);
    const unsigned kind = module && module->library ? flags : flags | unsigned(GlobalHeap::Moveable);
    const GlobalHeap::Block *block = size > LargestBlock ? nullptr : kernel.heap.Allocate(size, kind, NewOwner(kernel, flags));
    return block ? block->Handle() : uint16_t(0);
}

uint16_t GlobalReAlloc(Kernel &kernel, uint16_t handle, uint32_t size, uint16_t flags)
{
    GlobalHeap::Block *block = kernel.heap.Find(handle);
    if (!block)
        return 0;
    if (flags & GlobalHeap::Modify)
    {
        // USER takes over what a program puts on the clipboard: it stays when
        // the program ends.
        if (flags & GlobalHeap::Share)
            block->owner = NewOwner(kernel, flags);
        if (block->moveable)
            block->discardable = flags & GlobalHeap::Discardable;
        return handle;
    }
    if (!size)
        return flags & GlobalHeap::Moveable && kernel.heap.Discard(*block) ? handle : uint16_t(0);
    if (size > LargestBlock)
        return 0;
    if (!block->size)
        block->notify = false;
    const bool may_move = block->moveable || flags & GlobalHeap::Moveable;
    return kernel.heap.Resize(*block, size, flags & GlobalHeap::ZeroInit, may_move) ? block->Handle() : uint16_t(0);
}

uint16_t GlobalFree(Kernel &kernel, uint16_t handle)
{
    GlobalHeap::Block *const block = kernel.heap.Find(handle);
    return !block || kernel.FreeForProgram(*block) ? uint16_t(0) : handle;
}

uint32_t GlobalLock(Kernel &kernel, uint16_t handle)
{
    return kernel.LockMemory(handle);
}

uint16_t GlobalUnlock(Kernel &kernel, uint16_t handle)
{
    GlobalHeap::Block *block = kernel.heap.Find(handle);
    if (!block || !block->discardable || !block->locks)
        return 0;
    kernel.heap.Touch(*block);
    if (block->locks != 0xff)
        --block->locks;
    return block->locks;
}

uint32_t GlobalSize(Kernel &kernel, uint16_t handle)
{
    const GlobalHeap::Block *block = kernel.heap.Find(handle);
    return block ? block->size : 0;
}

// The handle, and the selector in DX
// Of a block that was thrown out it is what the caller gave.
uint32_t GlobalHandle(Kernel &kernel, uint16_t selector)
{
    const GlobalHeap::Block *block = kernel.heap.Find(selector);
    return block ? FarPointer(block->selector, block->size ? block->Handle() : selector) : 0;
}

uint16_t GlobalFlags(Kernel &kernel, uint16_t handle)
{
    const GlobalHeap::Block *block = kernel.heap.Find(handle);
    if (!block)
        return 0;
    return uint16_t(block->kind << 8 | (block->discardable ? 0x100 : 0) | (block->size ? 0 : 0x4000) | block->locks);
}

uint16_t LockSegment(Kernel &kernel, uint16_t selector)
{
    kernel.LockMemory(selector == 0xffff ? Caller(kernel).ds : selector);
    return selector;
}

uint16_t UnlockSegment(Kernel &kernel, uint16_t selector)
{
    GlobalUnlock(kernel, selector == 0xffff ? Caller(kernel).ds : selector);
    return selector;
}

// GlobalFix counts for every block, and keeps it where it is. Both return the
// handle and, in DX, the selector, which GDI uses.
uint32_t GlobalFix(Kernel &kernel, uint16_t handle)
{
    GlobalHeap::Block *block = kernel.heap.Find(handle);
    if (block && block->locks != 0xff)
        ++block->locks;
    return block ? FarPointer(block->selector, block->Handle()) : 0;
}

uint32_t GlobalUnfix(Kernel &kernel, uint16_t handle)
{
    GlobalHeap::Block *block = kernel.heap.Find(handle);
    if (block && block->locks && block->locks != 0xff)
        --block->locks;
    return block ? FarPointer(block->selector, block->Handle()) : 0;
}

uint32_t GlobalWire(Kernel &kernel, uint16_t handle)
{
    GlobalFix(kernel, handle);
    const GlobalHeap::Block *block = kernel.heap.Find(handle);
    return block && block->size ? FarPointer(block->selector, 0) : 0;
}

uint16_t GlobalUnWire(Kernel &kernel, uint16_t handle)
{
    GlobalUnfix(kernel, handle);
    const GlobalHeap::Block *block = kernel.heap.Find(handle);
    return block && block->locks ? uint16_t(0) : uint16_t(0xffff);
}

// They also count as GlobalFix and GlobalUnfix.
uint16_t GlobalPageLock(Kernel &kernel, uint16_t handle)
{
    GlobalFix(kernel, handle);
    GlobalHeap::Block *block = kernel.heap.Find(handle);
    return block ? ++block->page_locks : uint16_t(0);
}

uint16_t GlobalPageUnlock(Kernel &kernel, uint16_t handle)
{
    GlobalHeap::Block *block = kernel.heap.Find(handle);
    if (!block || !block->page_locks)
        return 0;
    GlobalUnfix(kernel, handle);
    return --block->page_locks;
}

uint32_t GlobalCompact(Kernel &kernel, uint32_t wanted)
{
    // More than there can be, such as -1, throws out all it can. In Standard mode the code that was used last has a place
    // of its own; here all code stays then.
    const bool everything = wanted >= GuestMemory::Size;
    if (everything)
        kernel.heap.DiscardAll(kernel.enhanced);
    const uint32_t largest = kernel.heap.Compact(everything ? 0 : wanted, true);
    return largest > ArenaSize ? std::min(largest - ArenaSize, LargestBlock) : 0;
}

uint32_t GetFreeSpace(Kernel &kernel, uint16_t) { return kernel.heap.TotalFree(); }

uint16_t GlobalLruOldest(Kernel &kernel, uint16_t handle)
{
    if (GlobalHeap::Block *block = kernel.heap.Find(handle))
        kernel.heap.MakeOldest(*block);
    return handle;
}

uint16_t GlobalLruNewest(Kernel &kernel, uint16_t handle)
{
    if (GlobalHeap::Block *block = kernel.heap.Find(handle))
        kernel.heap.Touch(*block);
    return handle;
}

// Below 640 KB: the selector, and the paragraph in DX
uint32_t GlobalDosAlloc(Kernel &kernel, uint32_t size)
{
    const GlobalHeap::Block *block = size ? kernel.heap.Allocate(size, 0, NewOwner(kernel, 0), true) : nullptr;
    return block ? (block->address >> 4) << 16 | block->selector : 0;
}

uint16_t FarGetOwner(Kernel &kernel, uint16_t handle)
{
    const GlobalHeap::Block *block = kernel.heap.Find(handle);
    return block ? block->owner : uint16_t(0);
}

uint16_t FarSetOwner(Kernel &kernel, uint16_t handle, uint16_t owner)
{
    GlobalHeap::Block *block = kernel.heap.Find(handle);
    if (!block)
        return 0;
    block->owner = owner;
    return 1;
}

// Free pages, and all of them. Only Enhanced mode has any.
uint32_t GetFreeMemInfo(Kernel &kernel)
{
    return kernel.enhanced ? (kernel.heap.TotalFree() / PageSize) << 16 | GuestMemory::Size / PageSize : 0xffffffff;
}
uint32_t SetSwapAreaSize(Kernel &, uint16_t size) { return size; }
uint16_t IsSharedSelector(Kernel &, uint16_t) { return 0; }

// --- The local heap

LocalHeap Heap(Kernel &kernel) { return LocalHeap(kernel, Caller(kernel).ds); }

uint16_t LocalInit(Kernel &kernel, uint16_t segment, uint16_t start, uint16_t end)
{
    return LocalHeap(kernel, segment ? segment : Caller(kernel).ds, true).Init(start, end);
}
uint16_t LocalAlloc(Kernel &kernel, uint16_t flags, uint16_t size) { return Heap(kernel).Alloc(flags, size); }
uint16_t LocalReAlloc(Kernel &kernel, uint16_t handle, uint16_t size, uint16_t flags)
{
    return Heap(kernel).ReAlloc(handle, size, flags);
}
uint16_t LocalFree(Kernel &kernel, uint16_t handle)
{
    Heap(kernel).Free(handle);
    return 0;
}
uint16_t LocalLock(Kernel &kernel, uint16_t handle) { return Heap(kernel).Lock(handle); }
uint16_t LocalUnlock(Kernel &kernel, uint16_t handle) { return Heap(kernel).Unlock(handle); }
uint16_t LocalSize(Kernel &kernel, uint16_t handle) { return Heap(kernel).Size(handle); }
uint16_t LocalHandle(Kernel &kernel, uint16_t address) { return Heap(kernel).Handle(address); }
uint16_t LocalFlags(Kernel &kernel, uint16_t handle) { return Heap(kernel).Flags(handle); }
uint16_t LocalCompact(Kernel &kernel, uint16_t wanted) { return Heap(kernel).Compact(wanted); }
uint32_t LocalNotify(Kernel &kernel, uint32_t function) { return Heap(kernel).SetNotify(function); }
uint16_t LocalShrink(Kernel &kernel, uint16_t segment, uint16_t size)
{
    return LocalHeap(kernel, segment ? segment : Caller(kernel).ds).Shrink(size);
}
uint16_t LocalCountFree(Kernel &kernel) { return Heap(kernel).CountFree(); }
uint16_t LocalHeapSize(Kernel &kernel) { return Heap(kernel).Total(); }
uint16_t LocalHandleDelta(Kernel &kernel, uint16_t delta) { return Heap(kernel).HandleDelta(delta); }

// Of a module's local heap: its size at most, and in DX what is free of that
uint32_t GetHeapSpaces(Kernel &kernel, uint16_t handle)
{
    const Module *module = kernel.ModuleOf(handle);
    return LocalHeap(kernel, module ? uint16_t(kernel.InstanceOf(*module) | 1) : handle).Spaces();
}

} // namespace

bool Kernel::FreeForProgram(GlobalHeap::Block &block)
{
    if (block.owner != block.selector) // those that own themselves are such tables
    {
        heap.Free(block);
        return true;
    }
    const Module *const module = ModuleOf(block.selector);
    Report(CallerPlace() + " wanted to free the table of " + (module ? module->name : "a task") + ", handle " + Hex(block.selector) +
           ", which Windows still needs; it stays");
    return false;
}

// Only discardable blocks count how often they are locked: the selector of any
// other stays good wherever the block moves.
uint32_t Kernel::LockMemory(uint16_t handle)
{
    GlobalHeap::Block *block = heap.Find(handle);
    if (!block || !block->size)
        return 0;
    if (block->discardable && block->locks != 0xff)
        ++block->locks;
    return FarPointer(block->selector, 0);
}

void AddMemoryFunctions(Exports &table)
{
    table.AddAlsoInCx(4, "LOCALINIT", LocalInit);
    table.AddAlsoInCx(5, "LOCALALLOC", LocalAlloc);
    table.AddAlsoInCx(6, "LOCALREALLOC", LocalReAlloc);
    table.Add(7, "LOCALFREE", LocalFree);
    table.AddAlsoInCx(8, "LOCALLOCK", LocalLock);
    table.AddAlsoInCx(9, "LOCALUNLOCK", LocalUnlock);
    table.AddAlsoInCx(10, "LOCALSIZE", LocalSize);
    table.Add(11, "LOCALHANDLE", LocalHandle);
    table.AddAlsoInCx(12, "LOCALFLAGS", LocalFlags);
    table.Add(13, "LOCALCOMPACT", LocalCompact);
    table.Add(14, "LOCALNOTIFY", LocalNotify);
    table.AddAlsoInCx(15, "GLOBALALLOC", GlobalAlloc);
    table.AddAlsoInCx(16, "GLOBALREALLOC", GlobalReAlloc);
    table.AddAlsoInCx(17, "GLOBALFREE", GlobalFree);
    table.AddAlsoInCx(18, "GLOBALLOCK", GlobalLock);
    table.AddAlsoInCx(19, "GLOBALUNLOCK", GlobalUnlock);
    table.Add(20, "GLOBALSIZE", GlobalSize);
    table.Add(21, "GLOBALHANDLE", GlobalHandle);
    table.AddAlsoInCx(22, "GLOBALFLAGS", GlobalFlags);
    table.Add(23, "LOCKSEGMENT", LockSegment);
    table.Add(24, "UNLOCKSEGMENT", UnlockSegment);
    table.Add(25, "GLOBALCOMPACT", GlobalCompact);
    table.Add(106, "SETSWAPAREASIZE", SetSwapAreaSize);
    table.Add(111, "GLOBALWIRE", GlobalWire);
    table.Add(112, "GLOBALUNWIRE", GlobalUnWire);
    table.Add(121, "LOCALSHRINK", LocalShrink);
    table.Add(138, "GETHEAPSPACES", GetHeapSpaces);
    table.Add(159, "GLOBALHANDLENORIP", GlobalHandle);
    table.Add(161, "LOCALCOUNTFREE", LocalCountFree);
    table.Add(162, "LOCALHEAPSIZE", LocalHeapSize);
    table.Add(163, "GLOBALLRUOLDEST", GlobalLruOldest);
    table.Add(164, "GLOBALLRUNEWEST", GlobalLruNewest);
    table.Add(169, "GETFREESPACE", GetFreeSpace);
    table.AddAlsoInCx(184, "GLOBALDOSALLOC", GlobalDosAlloc);
    table.AddAlsoInCx(185, "GLOBALDOSFREE", GlobalFree);
    table.Add(191, "GLOBALPAGELOCK", GlobalPageLock);
    table.Add(192, "GLOBALPAGEUNLOCK", GlobalPageUnlock);
    table.Add(197, "GLOBALFIX", GlobalFix);
    table.Add(198, "GLOBALUNFIX", GlobalUnfix);
    table.Add(310, "LOCALHANDLEDELTA", LocalHandleDelta);
    table.Add(316, "GETFREEMEMINFO", GetFreeMemInfo);
    table.Add(345, "ISSHAREDSELECTOR", IsSharedSelector);
    table.Add(403, "K403", FarSetOwner);
    table.Add(404, "K404", FarGetOwner);
}

} // namespace neo3x
