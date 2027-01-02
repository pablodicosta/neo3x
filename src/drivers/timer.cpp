// SPDX-License-Identifier: GPL-2.0-or-later
// TIMER, the driver behind MMSYSTEM's timeGetTime and timeSetEvent.
// docs/DRIVERS.md, "TIMER", describes the messages.
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "drivers/drivers.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"
#include "kernel/task.h"

namespace neo3x
{

uint16_t TimerEvents::Set(Event event, size_t most)
{
    const auto end = events.begin() + ptrdiff_t(std::min(most, events.size()));
    const auto free = std::find_if(events.begin(), end, [](const Event &one) { return !one.number; });
    if (free == end || event.period.count() == 0)
        return 0;
    // The original's have the place in the last digit, and others before it each time.
    event.number = uint16_t(++sequence << 4 | unsigned(free - events.begin() + 1));
    event.due = Clock::now() + event.period;
    *free = event;
    return event.number;
}

bool TimerEvents::End(uint16_t number)
{
    const auto event = std::find_if(events.begin(), events.end(), [&](const Event &one) { return number && one.number == number; });
    if (event == events.end())
        return false;
    *event = {};
    return true;
}

bool TimerEvents::AnyRuns() const
{
    return std::any_of(events.begin(), events.end(), [](const Event &event) { return event.number; });
}

TimerEvents::Clock::time_point TimerEvents::Next() const
{
    Clock::time_point next = Clock::time_point::max();
    for (const Event &event : events)
        if (event.number && !calling)
            next = std::min(next, event.due);
    return next;
}

void TimerEvents::Run(Drivers &drivers)
{
    if (calling) // one of the functions takes longer than the time to the next
        return;
    constexpr auto MostToMakeUp = std::chrono::seconds(1);
    const Clock::time_point now = Clock::now();
    for (Event &event : events)
    {
        if (!event.number || event.due > now)
            continue;
        const Event due = event;
        event.due += event.period;
        if (now - event.due > MostToMakeUp)
            event.due = now + event.period;
        if (!event.again)
            event = {};
        if (!due.function)
            continue;
        const Entered entered(calling);
        try
        {
            drivers.TellOfEvent(due);
        }
        catch (const TaskEnd &) // it was ended for a fault, and would be again
        {
            End(due.number);
            throw;
        }
    }
    drivers.Schedule();
}

namespace
{

enum Message : uint16_t
{
    // Of every driver that is opened with OpenDriver
    Load = 1, Enable = 2, Open = 3, Disable = 5, Install = 9,
    // MMSYSTEM's
    KillEvent = 0x800, SetEvent = 0x804, SystemTime = 0x808, Capabilities = 0x80c, BeginPeriod = 0x810, EndPeriod = 0x814,
};

constexpr uint32_t CannotDo = 97; // TIMERR_NOCANDO
constexpr uint16_t LongestPeriod = 55; // the clock's own, in milliseconds

uint32_t DriverProc(Kernel &kernel, uint32_t, uint16_t, uint16_t message, uint32_t first, uint32_t second)
{
    constexpr uint32_t CapabilitiesSize = 4, EventSize = 14;
    constexpr uint16_t Periodic = 1;
    // In Enhanced mode a virtual device driver has the events. It has room for less, and names no errors.
    constexpr size_t MostEvents = 15, MostEventsEnhanced = 8;
    const uint32_t refused = kernel.enhanced ? 0 : CannotDo;
    switch (message)
    {
    case Load:
    case Enable:
    case Open:
    case Disable:
        return 1;
    case Install:
        return 2;
    case SystemTime:
        return Milliseconds();
    case Capabilities: // the shortest and the longest time of an event
        if (uint8_t *const place = kernel.guest.At(first, CapabilitiesSize); place && second == CapabilitiesSize)
        {
            Store16(place, 1);
            Store16(place + 2, 0xffff);
            return 0;
        }
        return refused;
    case BeginPeriod: // the time is exact to the millisecond anyway
    case EndPeriod:
        return first >= 1 && first <= LongestPeriod ? 0 : refused;
    case SetEvent: // its place: delay, resolution, function, the user's double word, flags
        if (const uint8_t *const place = kernel.guest.At(first, EventSize))
        {
            TimerEvents::Event event;
            event.period = std::chrono::milliseconds(Load16(place));
            event.function = Load32(place + 4);
            event.user = Load32(place + 8);
            event.again = Load16(place + 12) & Periodic;
            const uint16_t number = kernel.drivers->events.Set(event, kernel.enhanced ? MostEventsEnhanced : MostEvents);
            kernel.drivers->Schedule();
            return number;
        }
        return 0;
    case KillEvent:
        return kernel.drivers->events.End(uint16_t(first)) ? 0 : refused;
    default:
        return 0;
    }
}

uint16_t Wep(Kernel &, uint16_t) { return 1; }

} // namespace

std::chrono::microseconds SinceStartOfWindows()
{
    using Clock = std::chrono::steady_clock;
    static const Clock::time_point start = Clock::now();
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start);
}

uint32_t Milliseconds() { return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(SinceStartOfWindows()).count()); }

void AddTimerDriver(Exports &table)
{
    table.Add(1, "WEP", Wep);
    table.Add(2, "DRIVERPROC", DriverProc);
}

} // namespace neo3x
