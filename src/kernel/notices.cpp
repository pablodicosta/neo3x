// SPDX-License-Identifier: GPL-2.0-or-later
// What programs are told that asked for it with TOOLHELP's NotifyRegister:
// segments, libraries and tasks that come and go, and errors. When each notice
// comes is as on the original (program `notices`).
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "cpu/native_cpu.h"
#include "kernel/exports.h"
#include "kernel/global_heap.h"
#include "kernel/kernel.h"
#include "kernel/module.h"
#include "kernel/task.h"
#include "kernel/toolhelp.h"

namespace neo3x
{

namespace
{

constexpr uint16_t High(uint32_t value) { return uint16_t(value >> 16); }

uint16_t NotifyRegister(Kernel &kernel, uint16_t handle, uint32_t function, uint16_t flags)
{
    const Task *const task = kernel.FindTask(handle);
    return task && kernel.listeners.Add({task->handle, function, flags});
}

uint16_t NotifyUnRegister(Kernel &kernel, uint16_t handle)
{
    const Task *const task = kernel.FindTask(handle);
    return task && kernel.listeners.Remove(task->handle);
}

} // namespace

void Kernel::Notify(Notice what, uint32_t data)
{
    const bool is_switch = what == Notice::TaskIn || what == Notice::TaskOut;
    // A function may change the list.
    for (size_t i = 0; i < listeners.all.size(); ++i)
    {
        const Listener one = listeners.all[i];
        const Task *const task = FindTask(one.task);
        if (!task || (is_switch && !(one.flags & Listener::WantsSwitches)))
            continue;
        Registers entry = guest.cpu.registers;
        Registers::Low(entry.eax, task->instance | 1); // as from MakeProcInstance
        if (uint16_t(CallGuest(one.function, entry, {uint16_t(what), High(data), uint16_t(data)})))
            return;
    }
}

void Kernel::NotifyLoaded(const Module &module, unsigned number)
{
    if (listeners.all.empty())
        return;
    const uint8_t *const entry = SegmentEntry(module, number);
    const auto others = std::count_if(tasks.begin(), tasks.end(), [&](const Task *task) { return task->module == &module; });
    // A selector, the number, the flags, how many instances there were, and the
    // module's name, which stands behind the structure
    constexpr unsigned NamePlace = 16;
    const uint32_t place = NoticeStructure({}, {});
    NoticeStructure({uint16_t(Load16(entry + table::Handle) | 1), uint16_t(number), Load16(entry + table::SegmentFlags), uint16_t(others),
                     uint16_t(place + NamePlace), High(place)},
                    module.name);
    Notify(Notice::SegmentLoaded, place);
}

void Kernel::NotifyLibraryStarts(const Module &library, uint32_t start)
{
    if (!listeners.all.empty())
        Notify(Notice::LibraryStarts, NoticeStructure({library.handle, High(start), uint16_t(start)}));
}

void Kernel::NotifyModuleGoes(const Module &module)
{
    if (listeners.all.empty())
        return;
    Notify(Notice::ModuleGoes, module.handle);
    for (unsigned number = 1; const uint8_t *const entry = SegmentEntry(module, number); ++number)
        if (const GlobalHeap::Block *const block = heap.Find(Load16(entry + table::Handle)); block && block->size)
            Notify(Notice::SegmentFreed, block->selector);
    Notify(Notice::SegmentFreed, module.handle);
}

void Kernel::NotifyError(uint16_t error, uint32_t information)
{
    if (!listeners.all.empty())
        Notify(Notice::Error, NoticeStructure({error, uint16_t(information), High(information)}));
}

void Kernel::NotifyBadParameter(uint16_t error, uint32_t function, uint32_t value)
{
    if (!listeners.all.empty())
        Notify(Notice::BadParameter,
               NoticeStructure({error, uint16_t(function), High(function), uint16_t(value), High(value)}));
}

void AddToolhelpNotices(Exports &table)
{
    table.Add(73, "NOTIFYREGISTER", NotifyRegister);
    table.Add(74, "NOTIFYUNREGISTER", NotifyUnRegister);
}

} // namespace neo3x
