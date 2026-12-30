// SPDX-License-Identifier: GPL-2.0-or-later
// TIMER, the driver behind MMSYSTEM's timeGetTime. It has no timer events yet:
// they come with sound. docs/DRIVERS.md, "TIMER", describes the messages.
#include <chrono>
#include <cstdint>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "drivers/drivers.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"

namespace neo3x
{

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
    constexpr uint32_t CapabilitiesSize = 4;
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
        return CannotDo;
    case BeginPeriod: // the time is exact to the millisecond anyway
    case EndPeriod:
        return first >= 1 && first <= LongestPeriod ? 0 : CannotDo;
    case KillEvent:
        return CannotDo;
    default: // SetEvent among them: no event
        return 0;
    }
}

uint16_t Wep(Kernel &, uint16_t) { return 1; }

} // namespace

uint32_t Milliseconds()
{
    using Clock = std::chrono::steady_clock;
    static const Clock::time_point start = Clock::now();
    return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
}

void AddTimerDriver(Exports &table)
{
    table.Add(1, "WEP", Wep);
    table.Add(2, "DRIVERPROC", DriverProc);
}

} // namespace neo3x
