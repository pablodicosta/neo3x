// SPDX-License-Identifier: GPL-2.0-or-later
// SYSTEM: the timers under all of Windows' own, and what drives there are.
#include <algorithm>
#include <cstdint>
#include "cpu/native_cpu.h"
#include "dos/files.h"
#include "drivers/drivers.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"
#include "kernel/task.h"

namespace neo3x
{

uint16_t Timers::Create(uint16_t milliseconds, uint32_t procedure)
{
    const auto free = std::find_if(timers.begin(), timers.end(), [](const Timer &timer) { return !timer.procedure; });
    if (free == timers.end() || !procedure)
        return 0;
    const unsigned period = std::max(1u, milliseconds * 1000u / TickMicroseconds);
    *free = {procedure, period, period};
    return uint16_t(FirstHandle + (free - timers.begin()) * HandleDistance);
}

uint16_t Timers::Kill(uint16_t handle)
{
    const unsigned number = unsigned(handle - FirstHandle) / HandleDistance;
    if (handle < FirstHandle || (handle - FirstHandle) % HandleDistance || number >= timers.size() || !timers[number].procedure)
        return handle;
    timers[number] = {};
    return 0;
}

bool Timers::AnyRuns() const
{
    return enabled && std::any_of(timers.begin(), timers.end(), [](const Timer &timer) { return timer.procedure; });
}

void Timers::Tick(Drivers &drivers)
{
    if (!enabled)
        return;
    ++ticks;
    if (calling) // one of the procedures takes longer than a tick
        return;
    const Entered entered(calling);
    for (unsigned number = 0; number < timers.size(); ++number)
    {
        Timer &timer = timers[number];
        if (!timer.procedure || --timer.left)
            continue;
        timer.left = timer.period;
        Registers entry = drivers.kernel.guest.cpu.registers;
        Registers::Low(entry.eax, uint16_t(FirstHandle + number * HandleDistance));
        try
        {
            drivers.TellAtTimer(timer.procedure, entry);
        }
        catch (const TaskEnd &) // it was ended for a fault, and would be again
        {
            timer = {};
            throw;
        }
    }
}

namespace
{

// 0: the length of a tick in microseconds; 1: the kind of a drive
uint32_t InquireSystem(Kernel &kernel, uint16_t question, uint16_t drive)
{
    return question == 0 ? Timers::TickMicroseconds : question == 1 ? uint32_t(kernel.dos.files.KindOf(drive)) : 0u;
}

uint16_t CreateSystemTimer(Kernel &kernel, uint16_t milliseconds, uint32_t procedure)
{
    return kernel.drivers->timers.Create(milliseconds, procedure);
}
uint16_t KillSystemTimer(Kernel &kernel, uint16_t handle) { return kernel.drivers->timers.Kill(handle); }
void EnableSystemTimers(Kernel &kernel) { kernel.drivers->timers.enabled = true; }
void DisableSystemTimers(Kernel &kernel) { kernel.drivers->timers.enabled = false; }
uint32_t GetSystemMsecCount(Kernel &kernel) { return kernel.drivers->timers.Milliseconds(); }

} // namespace

void AddSystemDriver(Exports &table)
{
    table.Add(1, "INQUIRESYSTEM", InquireSystem);
    table.Add(2, "CREATESYSTEMTIMER", CreateSystemTimer);
    table.Add(3, "KILLSYSTEMTIMER", KillSystemTimer);
    table.Add(4, "ENABLESYSTEMTIMERS", EnableSystemTimers);
    table.Add(5, "DISABLESYSTEMTIMERS", DisableSystemTimers);
    table.Add(6, "GETSYSTEMMSECCOUNT", GetSystemMsecCount);
}

} // namespace neo3x
