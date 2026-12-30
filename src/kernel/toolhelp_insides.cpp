// SPDX-License-Identifier: GPL-2.0-or-later
// neo3x's own TOOLHELP.DLL: what is inside a segment (local heaps, any memory,
// the calls on a stack), where a waiting task goes on, and USER's list of
// window classes. docs/KERNEL.md, "TOOLHELP", has what the original answers.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "cpu/ldt.h"
#include "cpu/native_cpu.h"
#include "kernel/atom.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"
#include "kernel/local_heap.h"
#include "kernel/module.h"
#include "kernel/task.h"
#include "kernel/toolhelp.h"

namespace neo3x
{

namespace
{

// --- Local heaps

namespace local_entry
{
constexpr unsigned Handle = 4, Address = 6, BlockSize = 8, Flags = 0x0a, Locks = 0x0c, Type = 0x0e, Heap = 0x10, HeapType = 0x12,
                   Next = 0x14, Size = 0x16;
constexpr uint16_t Fixed = 1, Free = 2, Moveable = 4; // flags
constexpr uint16_t FreeType = 0xff;
constexpr uint16_t UserHeap = 1, GdiHeap = 2;
} // namespace local_entry

// USER's and GDI's heaps are special to TOOLHELP; 0 for all others
uint16_t HeapType(const Kernel &kernel, uint16_t selector)
{
    const auto is_of = [&](const char *name) {
        const Module *const module = kernel.FindModule(name);
        return module && (kernel.InstanceOf(*module) | 1) == selector;
    };
    return is_of("USER") ? local_entry::UserHeap : is_of("GDI") ? local_entry::GdiHeap : uint16_t(0);
}

// What kind of object of GDI's this is, by the mark in it: 1 a pen, 2 a brush,
// and so on; 0 for another block
uint16_t GdiObjectType(const Kernel &kernel, uint16_t selector, uint16_t address)
{
    constexpr unsigned Mark = 2, FirstMark = 0x4f47, Types = 10, StockAndOthers = 0xa000;
    const uint8_t *const at = kernel.guest.At(FarPointer(selector, uint16_t(address + Mark)), 2);
    const unsigned mark = at ? Load16(at) & ~StockAndOthers : 0u;
    return mark >= FirstMark && mark < FirstMark + Types ? uint16_t(mark - FirstMark + 1) : uint16_t(0);
}

uint16_t LocalInfo(Kernel &kernel, uint32_t pointer, uint16_t handle)
{
    constexpr unsigned Items = 4, Size = 6;
    uint8_t *const info = ToolhelpStructure(kernel, pointer, Size);
    if (!info)
        return 0;
    // Without a heap there are none, and that is no error.
    const auto selector = uint16_t(handle | 1);
    Store16(info + Items, HasLocalHeap(kernel, selector) ? LocalHeap(kernel, selector).BlockCount() : uint16_t(0));
    return 1;
}

uint16_t TellLocal(Kernel &kernel, uint8_t *entry, uint16_t selector, uint16_t block)
{
    LocalHeap::BlockInfo one;
    if (!HasLocalHeap(kernel, selector) || !LocalHeap(kernel, selector).Tell(block, one))
        return 0;
    Store16(entry + local_entry::Handle, one.handle);
    Store16(entry + local_entry::Address, one.address);
    Store16(entry + local_entry::BlockSize, one.size);
    Store16(entry + local_entry::Flags, one.free ? local_entry::Free : one.moveable ? local_entry::Moveable : local_entry::Fixed);
    Store16(entry + local_entry::Locks, one.locks);
    const uint16_t heap_type = HeapType(kernel, selector);
    Store16(entry + local_entry::Type, one.free                             ? local_entry::FreeType
                                       : heap_type == local_entry::GdiHeap ? GdiObjectType(kernel, selector, one.address)
                                                                           : uint16_t(0));
    Store16(entry + local_entry::Heap, selector);
    Store16(entry + local_entry::HeapType, heap_type);
    Store16(entry + local_entry::Next, one.next);
    return 1;
}

uint16_t LocalFirst(Kernel &kernel, uint32_t pointer, uint16_t handle)
{
    uint8_t *const entry = ToolhelpStructure(kernel, pointer, local_entry::Size);
    return entry ? TellLocal(kernel, entry, uint16_t(handle | 1), 0) : uint16_t(0);
}

uint16_t LocalNext(Kernel &kernel, uint32_t pointer)
{
    uint8_t *const entry = ToolhelpStructure(kernel, pointer, local_entry::Size);
    const uint16_t next = entry ? Load16(entry + local_entry::Next) : uint16_t(0);
    return next ? TellLocal(kernel, entry, Load16(entry + local_entry::Heap), next) : uint16_t(0);
}

// --- Any memory

// So many bytes of the segment from this offset on, or as many as there are;
// their number is left in `count`. What kind of segment it is does not matter.
uint8_t *Reach(Kernel &kernel, uint16_t handle, uint32_t offset, uint32_t &count)
{
    const auto selector = uint16_t(handle | 1);
    const Segment *segment = kernel.guest.ldt.Find(selector);
    if (segment && !segment->present && kernel.SegmentMissing(selector))
        segment = kernel.guest.ldt.Find(selector);
    if (!segment || segment->expand_down || offset > segment->limit)
        count = 0;
    else
        count = std::min(count, segment->limit - offset + 1);
    return kernel.guest.ldt.Pointer(selector, offset, count);
}

uint32_t MemoryRead(Kernel &kernel, uint16_t selector, uint32_t offset, uint32_t buffer, uint32_t count)
{
    const uint8_t *const from = Reach(kernel, selector, offset, count);
    uint8_t *const to = from ? kernel.guest.At(buffer, count) : nullptr;
    if (!to)
        return 0;
    std::memmove(to, from, count);
    return count;
}

uint32_t MemoryWrite(Kernel &kernel, uint16_t selector, uint32_t offset, uint32_t buffer, uint32_t count)
{
    uint8_t *const to = Reach(kernel, selector, offset, count);
    const uint8_t *const from = to ? kernel.guest.At(buffer, count) : nullptr;
    if (!from)
        return 0;
    std::memmove(to, from, count);
    return count;
}

// --- The calls on a stack

namespace stack_entry
{
constexpr unsigned TaskHandle = 4, StackSegment = 6, Frame = 8, CodeSegment = 0x0a, CodeOffset = 0x0c, ModuleHandle = 0x0e,
                   SegmentNumber = 0x10, Flags = 0x12, Size = 0x14;
constexpr uint16_t FarCall = 0, NearCall = 1;
} // namespace stack_entry

void TellPlace(const Kernel &kernel, uint8_t *entry, uint16_t cs, uint16_t ip, uint16_t frame, uint16_t kind)
{
    const Module *const module = kernel.ModuleOf(cs);
    Store16(entry + stack_entry::Frame, frame);
    Store16(entry + stack_entry::CodeSegment, cs);
    Store16(entry + stack_entry::CodeOffset, ip);
    Store16(entry + stack_entry::ModuleHandle, module ? module->handle : uint16_t(0));
    Store16(entry + stack_entry::SegmentNumber, module ? uint16_t(kernel.SegmentNumber(*module, cs)) : uint16_t(0));
    Store16(entry + stack_entry::Flags, kind);
}

uint16_t StackTraceCsIpFirst(Kernel &kernel, uint32_t pointer, uint16_t ss, uint16_t cs, uint16_t ip, uint16_t bp)
{
    uint8_t *const entry = ToolhelpStructure(kernel, pointer, stack_entry::Size);
    if (!entry)
        return 0;
    Store16(entry + stack_entry::TaskHandle, kernel.current ? kernel.current->handle : uint16_t(0));
    Store16(entry + stack_entry::StackSegment, ss);
    TellPlace(kernel, entry, cs, ip, bp, stack_entry::FarCall);
    return 1;
}

// A task that waits; the running one has no place to go on.
Task *Waiting(const Kernel &kernel, uint16_t handle)
{
    Task *const task = handle ? kernel.FindTask(handle) : nullptr;
    return task == kernel.current ? nullptr : task;
}

uint16_t StackTraceFirst(Kernel &kernel, uint32_t pointer, uint16_t handle)
{
    uint8_t *const entry = ToolhelpStructure(kernel, pointer, stack_entry::Size);
    const Task *const task = Waiting(kernel, handle);
    if (!entry || !task)
        return 0;
    const Registers &r = task->registers;
    Store16(entry + stack_entry::TaskHandle, task->handle);
    Store16(entry + stack_entry::StackSegment, r.ss);
    TellPlace(kernel, entry, r.cs, r.ip(), uint16_t(r.ebp), stack_entry::FarCall);
    return 1;
}

// A function's frame begins with the BP of the one that called it. Bit 0 there
// says that the call was a far one; without it, that is a guess.
uint16_t StackTraceNext(Kernel &kernel, uint32_t pointer)
{
    constexpr unsigned FrameSize = 6, ReturnOffset = 2, ReturnSegment = 4;
    uint8_t *const entry = ToolhelpStructure(kernel, pointer, stack_entry::Size);
    if (!entry)
        return 0;
    const uint16_t ss = Load16(entry + stack_entry::StackSegment), frame = Load16(entry + stack_entry::Frame);
    const uint8_t *const words = kernel.guest.At(FarPointer(ss, frame), FrameSize);
    const uint16_t saved = words ? Load16(words) : uint16_t(0), next = saved & ~1;
    if (next <= frame || !kernel.guest.At(FarPointer(ss, next), 2))
        return 0;
    const uint16_t ip = Load16(words + ReturnOffset), cs = Load16(words + ReturnSegment);
    const Segment *const segment = kernel.guest.ldt.Find(cs);
    const bool far_call = saved & 1 || (segment && segment->code && ip <= segment->limit && (cs & 3) == 3);
    TellPlace(kernel, entry, far_call ? cs : Load16(entry + stack_entry::CodeSegment), ip, next,
              far_call ? stack_entry::FarCall : stack_entry::NearCall);
    return 1;
}

// --- Where a task goes on

uint32_t TaskGetCsIp(Kernel &kernel, uint16_t handle)
{
    const Task *const task = Waiting(kernel, handle);
    return task ? FarPointer(task->registers.cs, task->registers.ip()) : 0;
}

uint32_t TaskSetCsIp(Kernel &kernel, uint16_t handle, uint16_t cs, uint16_t ip)
{
    Task *const task = Waiting(kernel, handle);
    if (!task)
        return 0;
    const uint32_t before = FarPointer(task->registers.cs, task->registers.ip());
    task->registers.cs = cs;
    task->registers.eip = ip;
    return before;
}

uint16_t TaskSwitch(Kernel &kernel, uint16_t handle, uint32_t place)
{
    if (!TaskSetCsIp(kernel, handle, uint16_t(place >> 16), uint16_t(place)))
        return 0;
    kernel.YieldTo(handle);
    return 1;
}

// --- USER's window classes: a list in its own segment

namespace class_entry
{
constexpr unsigned Owner = 4, Name = 6, NameRoom = 256, Next = 0x106, Size = 0x108;
}

uint16_t TellClass(Kernel &kernel, uint8_t *entry, uint16_t place)
{
    // Of USER's structure, which begins with the next one
    constexpr unsigned Mark = 2, NameAtom = 4, ModuleHandle = 0x14, NeededSize = 0x16;
    constexpr uint16_t MarkValue = 0x4b4e; // "NK"
    const Module *const user = kernel.FindModule("USER");
    const auto segment = uint16_t(user ? kernel.InstanceOf(*user) | 1 : 0);
    const uint8_t *const one = place ? kernel.guest.At(FarPointer(segment, place), NeededSize) : nullptr;
    if (!entry || !one || Load16(one + Mark) != MarkValue)
        return 0;
    Store16(entry + class_entry::Owner, Load16(one + ModuleHandle));
    Store16(entry + class_entry::Next, Load16(one));
    StoreName(entry + class_entry::Name, AtomName(kernel, segment, Load16(one + NameAtom)), class_entry::NameRoom);
    return 1;
}

uint16_t ClassFirst(Kernel &kernel, uint32_t pointer)
{
    if (!ToolhelpStructure(kernel, pointer, class_entry::Size))
        return 0;
    const uint16_t first = kernel.FirstWindowClass(); // USER may move the program's memory
    return TellClass(kernel, ToolhelpStructure(kernel, pointer, class_entry::Size), first);
}

uint16_t ClassNext(Kernel &kernel, uint32_t pointer)
{
    uint8_t *const entry = ToolhelpStructure(kernel, pointer, class_entry::Size);
    return entry ? TellClass(kernel, entry, Load16(entry + class_entry::Next)) : uint16_t(0);
}

} // namespace

void AddToolhelpInsides(Exports &table)
{
    table.Add(56, "LOCALINFO", LocalInfo);
    table.Add(57, "LOCALFIRST", LocalFirst);
    table.Add(58, "LOCALNEXT", LocalNext);
    table.Add(66, "STACKTRACEFIRST", StackTraceFirst);
    table.Add(67, "STACKTRACECSIPFIRST", StackTraceCsIpFirst);
    table.Add(68, "STACKTRACENEXT", StackTraceNext);
    table.Add(69, "CLASSFIRST", ClassFirst);
    table.Add(70, "CLASSNEXT", ClassNext);
    table.Add(78, "MEMORYREAD", MemoryRead);
    table.Add(79, "MEMORYWRITE", MemoryWrite);
    table.Add(81, "TASKSETCSIP", TaskSetCsIp);
    table.Add(82, "TASKGETCSIP", TaskGetCsIp);
    table.Add(83, "TASKSWITCH", TaskSwitch);
}

} // namespace neo3x
