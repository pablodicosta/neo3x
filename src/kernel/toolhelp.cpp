// SPDX-License-Identifier: GPL-2.0-or-later
// neo3x's own TOOLHELP.DLL, because the original reads KRNL386's private tables:
// modules, tasks, blocks of global memory, and general numbers. The structures
// are those of the SDK (Programmer's Reference, volume 3), and docs/KERNEL.md,
// "TOOLHELP", says what the original answers.
#include "kernel/toolhelp.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "drivers/drivers.h"
#include "kernel/dpmi.h"
#include "kernel/exports.h"
#include "kernel/global_heap.h"
#include "kernel/kernel.h"
#include "kernel/local_heap.h"
#include "kernel/module.h"
#include "kernel/task.h"

namespace neo3x
{

namespace
{

uint16_t GlobalHandleToSel(Kernel &, uint16_t handle) { return handle | 1; }

// --- Modules

namespace module_entry
{
constexpr unsigned Name = 4, NameRoom = 10, Handle = 0x0e, Usage = 0x10, Path = 0x12, PathRoom = 256, Next = 0x112, Size = 0x114;
}

// Of the module's own handle; 0 if there is none
uint16_t TellModule(const Kernel &kernel, uint8_t *entry, uint16_t handle)
{
    const auto found = std::find_if(kernel.modules.begin(), kernel.modules.end(),
                                    [&](const auto &one) { return handle && (one->handle | 1) == (handle | 1); });
    if (!entry || found == kernel.modules.end())
        return 0;
    const Module &module = **found;
    const uint8_t *const header = kernel.Table(module);
    StoreName(entry + module_entry::Name, module.name, module_entry::NameRoom);
    Store16(entry + module_entry::Handle, module.handle);
    Store16(entry + module_entry::Usage, Load16(header + table::Usage));
    StoreName(entry + module_entry::Path, module.path, module_entry::PathRoom);
    Store16(entry + module_entry::Next, Load16(header + table::Next));
    return module.handle;
}

uint16_t ModuleFirst(Kernel &kernel, uint32_t pointer)
{
    return TellModule(kernel, ToolhelpStructure(kernel, pointer, module_entry::Size), kernel.modules.front()->handle) != 0;
}

uint16_t ModuleNext(Kernel &kernel, uint32_t pointer)
{
    uint8_t *const entry = ToolhelpStructure(kernel, pointer, module_entry::Size);
    return entry && TellModule(kernel, entry, Load16(entry + module_entry::Next)) != 0;
}

uint16_t ModuleFindName(Kernel &kernel, uint32_t pointer, uint32_t name)
{
    std::string wanted;
    if (!kernel.guest.ReadString(name, wanted))
        return 0;
    for (const auto &module : kernel.modules)
        if (module->name == wanted) // small letters are others
            return TellModule(kernel, ToolhelpStructure(kernel, pointer, module_entry::Size), module->handle);
    return 0;
}

uint16_t ModuleFindHandle(Kernel &kernel, uint32_t pointer, uint16_t handle)
{
    return TellModule(kernel, ToolhelpStructure(kernel, pointer, module_entry::Size), handle);
}

// --- Tasks

namespace task_entry
{
constexpr unsigned Handle = 4, Parent = 6, Instance = 8, ModuleHandle = 0x0a, StackSegment = 0x0c, StackPointer = 0x0e,
                   StackTop = 0x10, Events = 0x16, Queue = 0x18, Name = 0x1a, NameRoom = 10, Psp = 0x24, Next = 0x26, Size = 0x28;
constexpr unsigned StackWords = 0x0a, StackWordsSize = 6; // of the task's data segment: lowest, least used, highest
}

uint16_t TellTask(const Kernel &kernel, uint8_t *entry, uint16_t handle)
{
    const Task *const task = handle ? kernel.FindTask(handle) : nullptr;
    if (!entry || !task)
        return 0;
    const uint8_t *const database = kernel.Database(*task);
    const auto copy = [&](unsigned to, unsigned from) { Store16(entry + to, Load16(database + from)); };
    Store16(entry + task_entry::Handle, task->handle);
    copy(task_entry::Parent, tdb::Parent);
    copy(task_entry::Instance, tdb::Instance);
    copy(task_entry::ModuleHandle, tdb::ModuleHandle);
    copy(task_entry::StackSegment, tdb::StackSegment);
    copy(task_entry::StackPointer, tdb::StackPointer);
    if (const uint8_t *const words = kernel.guest.At(FarPointer(uint16_t(task->instance | 1), task_entry::StackWords), task_entry::StackWordsSize))
        std::copy_n(words, task_entry::StackWordsSize, entry + task_entry::StackTop);
    copy(task_entry::Events, tdb::Events);
    copy(task_entry::Queue, tdb::Queue);
    StoreName(entry + task_entry::Name, task->module->name, task_entry::NameRoom);
    copy(task_entry::Psp, tdb::Psp);
    copy(task_entry::Next, tdb::Next);
    return 1;
}

uint16_t TaskFirst(Kernel &kernel, uint32_t pointer)
{
    return TellTask(kernel, ToolhelpStructure(kernel, pointer, task_entry::Size), kernel.tasks.empty() ? uint16_t(0) : kernel.tasks.front()->handle);
}

uint16_t TaskNext(Kernel &kernel, uint32_t pointer)
{
    uint8_t *const entry = ToolhelpStructure(kernel, pointer, task_entry::Size);
    return entry ? TellTask(kernel, entry, Load16(entry + task_entry::Next)) : uint16_t(0);
}

uint16_t TaskFindHandle(Kernel &kernel, uint32_t pointer, uint16_t handle)
{
    return TellTask(kernel, ToolhelpStructure(kernel, pointer, task_entry::Size), handle);
}

// --- Blocks of global memory

namespace global_entry
{
constexpr unsigned Address = 4, BlockSize = 8, Handle = 0x0c, Locks = 0x0e, PageLocks = 0x10, Flags = 0x12, HasLocalHeap = 0x14,
                   Owner = 0x16, Type = 0x18, Data = 0x1a, Next = 0x1c, NextOfKind = 0x20, Size = 0x24;
constexpr unsigned OfTask = 0x100; // a flag
enum Kind : uint16_t
{
    Unknown,
    DataGroup,
    DataSegment,
    CodeSegment,
    TaskDatabase,
    Resource,
    ModuleTable,
    Free,
    Sentinel = 9,
};
} // namespace global_entry

using Piece = GlobalHeap::Piece;

// What is in the block, and more about it: the number of a segment, or the
// type of a resource
global_entry::Kind Contents(const Kernel &kernel, const GlobalHeap::Block &block, uint16_t &data)
{
    data = 0;
    if (kernel.FindTask(block.selector))
        return global_entry::TaskDatabase;
    const Module *const module = kernel.ModuleOf(block.selector);
    if (!module)
        return global_entry::Unknown;
    if (module->handle == block.selector)
        return global_entry::ModuleTable;
    if (const unsigned number = kernel.SegmentNumber(*module, block.selector))
    {
        data = uint16_t(number);
        if (number == Load16(kernel.Table(*module) + table::DataSegment))
            return global_entry::DataGroup;
        return block.code ? global_entry::CodeSegment : global_entry::DataSegment;
    }
    if (block.kind == GlobalHeap::Block::DataSegment) // of another instance than the last
    {
        data = Load16(kernel.Table(*module) + table::DataSegment);
        return global_entry::DataGroup;
    }
    data = kernel.ResourceType(block.Handle());
    return data ? global_entry::Resource : global_entry::Unknown;
}

void TellPiece(const Kernel &kernel, uint8_t *entry, const Piece &piece)
{
    std::fill(entry + global_entry::Address, entry + global_entry::Size, uint8_t(0));
    Store32(entry + global_entry::Address, piece.address);
    Store32(entry + global_entry::BlockSize, piece.size);
    if (!piece.block)
    {
        Store16(entry + global_entry::Type, piece.size ? global_entry::Free : global_entry::Sentinel);
        return;
    }
    const GlobalHeap::Block &block = *piece.block;
    const Task *const task = kernel.TaskOfPsp(block.owner);
    uint16_t data = 0;
    const global_entry::Kind type = Contents(kernel, block, data);
    Store16(entry + global_entry::Handle, block.Handle());
    Store16(entry + global_entry::Locks, block.locks);
    Store16(entry + global_entry::PageLocks, block.page_locks);
    Store16(entry + global_entry::Flags, uint16_t(block.kind | (task ? global_entry::OfTask : 0u)));
    Store16(entry + global_entry::HasLocalHeap, HasLocalHeap(kernel, block.selector));
    Store16(entry + global_entry::Owner, task ? task->handle : block.owner);
    Store16(entry + global_entry::Type, type);
    Store16(entry + global_entry::Data, data);
}

uint16_t TellBlock(const Kernel &kernel, uint32_t pointer, const GlobalHeap::Block *block)
{
    uint8_t *const entry = ToolhelpStructure(kernel, pointer, global_entry::Size);
    if (!entry || !block || !block->size)
        return 0;
    TellPiece(kernel, entry, {block->address, block->size, block});
    return 1;
}

uint16_t GlobalEntryHandle(Kernel &kernel, uint32_t pointer, uint16_t handle)
{
    return TellBlock(kernel, pointer, kernel.heap.Find(handle));
}

uint16_t GlobalEntryModule(Kernel &kernel, uint32_t pointer, uint16_t handle, uint16_t number)
{
    const Module *const module = kernel.ModuleOf(handle);
    const uint8_t *const segment = module ? kernel.SegmentEntry(*module, number) : nullptr;
    return segment ? TellBlock(kernel, pointer, kernel.heap.Find(Load16(segment + table::Handle))) : uint16_t(0);
}

// The list that a program walks: all, those that can be thrown out (the oldest
// first), or the free ones. The first and the last end where the heap ends.
enum List : uint16_t
{
    All,
    Discardable,
    FreeOnes,
};
std::vector<Piece> Pieces(const Kernel &kernel, uint16_t kind)
{
    std::vector<Piece> pieces = kernel.heap.Pieces();
    if (kind == All)
        return pieces;
    std::erase_if(pieces, [&](const Piece &one) { return kind == Discardable ? !one.block || !one.block->discardable : one.block != nullptr; });
    if (kind == Discardable)
        std::stable_sort(pieces.begin(), pieces.end(), [](const Piece &a, const Piece &b) { return a.block->used < b.block->used; });
    return pieces;
}

uint16_t TellPieceAt(const Kernel &kernel, uint8_t *entry, const std::vector<Piece> &pieces, std::vector<Piece>::const_iterator at, uint16_t kind)
{
    if (at == pieces.end())
        return 0;
    TellPiece(kernel, entry, *at);
    const auto next = at + 1;
    Store32(entry + (kind == All ? global_entry::Next : global_entry::NextOfKind), next == pieces.end() ? 0 : next->address);
    return 1;
}

uint16_t GlobalFirst(Kernel &kernel, uint32_t pointer, uint16_t kind)
{
    uint8_t *const entry = ToolhelpStructure(kernel, pointer, global_entry::Size);
    const std::vector<Piece> pieces = Pieces(kernel, kind);
    return entry ? TellPieceAt(kernel, entry, pieces, pieces.begin(), kind) : uint16_t(0);
}

uint16_t GlobalNext(Kernel &kernel, uint32_t pointer, uint16_t kind)
{
    uint8_t *const entry = ToolhelpStructure(kernel, pointer, global_entry::Size);
    const uint32_t address = entry ? Load32(entry + (kind == All ? global_entry::Next : global_entry::NextOfKind)) : 0;
    if (!address)
        return 0;
    const std::vector<Piece> pieces = Pieces(kernel, kind);
    return TellPieceAt(kernel, entry, pieces, std::find_if(pieces.begin(), pieces.end(), [&](const Piece &one) { return one.address == address; }), kind);
}

uint16_t GlobalInfo(Kernel &kernel, uint32_t pointer)
{
    constexpr unsigned Items = 4, Free = 6, CanBeThrownOut = 8, Size = 0x0a;
    uint8_t *const info = ToolhelpStructure(kernel, pointer, Size);
    if (!info)
        return 0;
    // The original counts one more at the beginning, which no walk shows, but
    // not the end as a free one.
    Store16(info + Items, uint16_t(Pieces(kernel, All).size() + 1));
    Store16(info + Free, uint16_t(Pieces(kernel, FreeOnes).size() - 1));
    Store16(info + CanBeThrownOut, uint16_t(Pieces(kernel, Discardable).size()));
    return 1;
}

// --- Numbers

uint16_t SystemHeapInfo(Kernel &kernel, uint32_t pointer)
{
    constexpr unsigned UserFree = 4, GdiFree = 6, UserSegment = 8, GdiSegment = 0x0a, Size = 0x0c;
    const Module *const user = kernel.FindModule("USER"), *const gdi = kernel.FindModule("GDI");
    if (!ToolhelpStructure(kernel, pointer, Size) || !user || !gdi)
        return 0;
    // USER may move the program's memory.
    const unsigned user_free = kernel.FreeResources(Kernel::OfUser), gdi_free = kernel.FreeResources(Kernel::OfGdi);
    uint8_t *const info = ToolhelpStructure(kernel, pointer, Size);
    Store16(info + UserFree, uint16_t(user_free));
    Store16(info + GdiFree, uint16_t(gdi_free));
    Store16(info + UserSegment, kernel.InstanceOf(*user));
    Store16(info + GdiSegment, kernel.InstanceOf(*gdi));
    return 1;
}

uint16_t MemManInfo(Kernel &kernel, uint32_t pointer)
{
    constexpr unsigned Numbers = 4, Count = 9, PageSizePlace = Numbers + Count * 4, Size = PageSizePlace + 2;
    uint8_t *const info = kernel.guest.At(pointer, Size); // the only one that takes any size, which some programs forget to tell
    if (!info)
        return 0;
    TellFreeMemory(kernel, info + Numbers, Count);
    Store16(info + PageSizePlace, PageSize);
    return 1;
}

uint16_t TimerCount(Kernel &kernel, uint32_t pointer)
{
    constexpr unsigned SinceStart = 4, OfThisMachine = 8, Size = 0x0c;
    uint8_t *const info = ToolhelpStructure(kernel, pointer, Size);
    if (!info)
        return 0;
    const uint32_t now = Milliseconds();
    Store32(info + SinceStart, now);
    Store32(info + OfThisMachine, now);
    return 1;
}

uint16_t Wep(Kernel &, uint16_t) { return 1; }

} // namespace

uint8_t *ToolhelpStructure(const Kernel &kernel, uint32_t pointer, uint32_t size)
{
    uint8_t *const at = kernel.guest.At(pointer, size);
    return at && Load32(at) == size ? at : nullptr;
}

void StoreName(uint8_t *at, std::string_view name, size_t room)
{
    const size_t length = std::min(name.size(), room - 1);
    std::copy_n(name.begin(), length, at);
    at[length] = 0;
}

void AddToolhelp(Exports &table)
{
    AddToolhelpInsides(table);
    AddToolhelpNotices(table);
    AddToolhelpCatchers(table);
    table.Add(1, "WEP", Wep);
    table.Add(50, "GLOBALHANDLETOSEL", GlobalHandleToSel);
    table.Add(51, "GLOBALFIRST", GlobalFirst);
    table.Add(52, "GLOBALNEXT", GlobalNext);
    table.Add(53, "GLOBALINFO", GlobalInfo);
    table.Add(54, "GLOBALENTRYHANDLE", GlobalEntryHandle);
    table.Add(55, "GLOBALENTRYMODULE", GlobalEntryModule);
    table.Add(59, "MODULEFIRST", ModuleFirst);
    table.Add(60, "MODULENEXT", ModuleNext);
    table.Add(61, "MODULEFINDNAME", ModuleFindName);
    table.Add(62, "MODULEFINDHANDLE", ModuleFindHandle);
    table.Add(63, "TASKFIRST", TaskFirst);
    table.Add(64, "TASKNEXT", TaskNext);
    table.Add(65, "TASKFINDHANDLE", TaskFindHandle);
    table.Add(71, "SYSTEMHEAPINFO", SystemHeapInfo);
    table.Add(72, "MEMMANINFO", MemManInfo);
    table.Add(80, "TIMERCOUNT", TimerCount);
}

} // namespace neo3x
