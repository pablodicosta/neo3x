// SPDX-License-Identifier: GPL-2.0-or-later
// Functions of programs that get the faults of all programs: TOOLHELP's
// InterruptRegister, for debuggers and tools such as Dr. Watson; and
// TerminateApp. What they find is as on the original (program `catches`).
#include <algorithm>
#include <cstdint>
#include <iterator>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "cpu/native_cpu.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"
#include "kernel/task.h"
#include "kernel/toolhelp.h"

namespace neo3x
{

namespace
{

constexpr unsigned SingleStep = 1, Breakpoint = 3;
constexpr uint8_t Caught[] = {0, SingleStep, Breakpoint, 6, 12, 13, 14}; // faults and interrupts that are told

// What such a function finds on the stack: where to return to, if it does not
// want the fault; AX; the number; whose turn is next; and what an interrupt
// leaves there, which it may change before its IRET. Behind that the place of
// the program's stack, if that had no room.
namespace frame
{
constexpr unsigned Return = 0, Ax = 4, Number = 6, Next = 8, Ip = 0x0a, Cs = 0x0c, Flags = 0x0e, Size = 0x10, Sp = 0x10, Ss = 0x12,
                   SizeElsewhere = 0x14;
constexpr unsigned AfterReturn = Ax; // what the stub took from the stack already
constexpr uint16_t Elsewhere = 0x8000; // of the number
constexpr unsigned LeastRoom = 128;
} // namespace frame

uint16_t InterruptRegister(Kernel &kernel, uint16_t handle, uint32_t function)
{
    const Task *const task = kernel.FindTask(handle);
    return task && kernel.catchers.Add({task->handle, function, 0});
}

uint16_t InterruptUnRegister(Kernel &kernel, uint16_t handle)
{
    const Task *const task = kernel.FindTask(handle);
    return task && kernel.catchers.Remove(task->handle);
}

// Without the flag 1 there is a box first.
void TerminateApp(Kernel &kernel, uint16_t handle, uint16_t flags)
{
    constexpr uint16_t WithoutBox = 1;
    const Task *const task = kernel.FindTask(handle);
    if (!task)
        return;
    if (!(flags & WithoutBox) && task == kernel.current)
        kernel.ShowErrorBox(kernel.guest.cpu.registers, kernel.ProgramName() + " will close.", Kernel::ErrorTitle);
    kernel.EndOther(*task);
}

void EndItself(Kernel &kernel) { kernel.Exit(0xff); }
void CatcherReturned(Kernel &kernel) { kernel.PassOn(); }

} // namespace

bool Kernel::Listeners::Add(const Listener &one)
{
    if (std::any_of(all.begin(), all.end(), [&](const Listener &other) { return other.task == one.task; }))
        return false;
    all.push_back(one);
    return true;
}

bool Kernel::Listeners::Remove(uint16_t task)
{
    return std::erase_if(all, [&](const Listener &one) { return one.task == task; }) != 0;
}

bool Kernel::GiveToCatcher(unsigned number, uint16_t error, unsigned first)
{
    if (std::find(std::begin(Caught), std::end(Caught), number) == std::end(Caught) || first >= catchers.all.size())
        return false;
    const Listener one = catchers.all[first];
    Registers &r = guest.cpu.registers;
    const Registers before = r;
    const bool elsewhere = r.sp() < frame::LeastRoom || !guest.At(FarPointer(r.ss, uint16_t(r.sp() - frame::LeastRoom)), frame::LeastRoom);
    if (elsewhere)
        UseFaultStack(r);
    Registers::Low(r.esp, uint16_t(r.sp() - (elsewhere ? frame::SizeElsewhere : frame::Size)));
    uint8_t *const at = guest.At(FarPointer(r.ss, r.sp()), frame::Size);
    Store32(at + frame::Return, catcher_return);
    Store16(at + frame::Ax, before.ax());
    Store16(at + frame::Number, uint16_t(number | (elsewhere ? frame::Elsewhere : 0u)));
    Store16(at + frame::Next, uint16_t(first + 1));
    Store16(at + frame::Ip, before.ip());
    Store16(at + frame::Cs, before.cs);
    Store16(at + frame::Flags, uint16_t(before.eflags));
    if (elsewhere)
    {
        Store16(at + frame::Sp, before.sp());
        Store16(at + frame::Ss, before.ss);
    }
    caught_error = error;
    r.cs = uint16_t(one.function >> 16);
    r.eip = one.function & 0xffff;
    return true;
}

void Kernel::PassOn()
{
    Registers &r = guest.cpu.registers;
    const auto place = uint16_t(r.sp() - 2 * 2 - frame::AfterReturn);
    const uint8_t *const at = guest.At(FarPointer(r.ss, place), frame::Size);
    if (!at)
        Exit(0xff);
    const unsigned number = Load16(at + frame::Number) & ~frame::Elsewhere, next = Load16(at + frame::Next);
    const bool elsewhere = Load16(at + frame::Number) & frame::Elsewhere;
    Registers::Low(r.eax, Load16(at + frame::Ax));
    r.eip = Load16(at + frame::Ip);
    r.cs = Load16(at + frame::Cs);
    Registers::Low(r.eflags, Load16(at + frame::Flags));
    Registers::Low(r.esp, elsewhere ? Load16(at + frame::Sp) : uint16_t(place + frame::Size));
    if (elsewhere)
        r.ss = Load16(at + frame::Ss);
    if (GiveToCatcher(number, caught_error, next))
        return;
    if (number == SingleStep || number == Breakpoint)
        InterruptUncaught(number);
    else
        FaultUncaught({Event::Exception, number, caught_error, 0, 0});
}

void Kernel::EndOther(const Task &task)
{
    if (&task == current)
        Exit(0xff);
    GoOnAt(task.handle, end_itself);
}

bool Kernel::GoOnAt(uint16_t handle, uint32_t place)
{
    Task *const task = handle ? FindTask(handle) : nullptr;
    if (!task || task == current)
        return false;
    task->registers.cs = uint16_t(place >> 16);
    task->registers.eip = place & 0xffff;
    // It gets a turn even if it waits for something. Taking that takes the event.
    uint8_t *const events = Database(*task) + tdb::Events;
    if (!Load16(events))
        Store16(events, 1);
    YieldTo(handle);
    return true;
}

void AddCatcherFunctions(Exports &table)
{
    table.Add(0, "CatcherReturned", CatcherReturned);
    table.Add(0, "EndItself", EndItself);
}

void AddToolhelpCatchers(Exports &table)
{
    table.Add(75, "INTERRUPTREGISTER", InterruptRegister);
    table.Add(76, "INTERRUPTUNREGISTER", InterruptUnRegister);
    table.Add(77, "TERMINATEAPP", TerminateApp);
}

} // namespace neo3x
