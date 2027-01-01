// SPDX-License-Identifier: GPL-2.0-or-later
// The few ports of a PC's hardware that programs of Windows use themselves. All others
// are faults of the program.
#include <algorithm>
#include <cstdint>
#include "cpu/bytes.h"
#include "cpu/memory.h"
#include "cpu/native_cpu.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

enum Port : uint16_t
{
    FirstController = 0x20, // of interrupts
    ClockRegister = 0x70,   // of the clock chip (CMOS): which one,
    ClockValue = 0x71,      // and what it has
    SecondController = 0xa0,
    CoprocessorLatch = 0xf0,
};

} // namespace

// What the clock chip has. Programs ask it how much memory there is.
uint8_t Kernel::ReadClockChip()
{
    enum : uint8_t
    {
        Battery = 0x0d,
        LowMemory = 0x15, // in KB, two registers each
        HighMemory = 0x17,
        HighMemoryAgain = 0x30,
    };
    constexpr unsigned Kilobyte = 1024, LowKilobytes = 640, FirstMegabyte = 1024, MostKilobytes = 0xffff;
    constexpr uint8_t BatteryIsGood = 0x80;
    const unsigned high = std::min(GuestMemory::Size / Kilobyte - FirstMegabyte, MostKilobytes);
    switch (clock_register)
    {
    case Battery: return BatteryIsGood;
    case LowMemory: return uint8_t(LowKilobytes);
    case LowMemory + 1: return uint8_t(LowKilobytes >> 8);
    case HighMemory:
    case HighMemoryAgain: return uint8_t(high);
    case HighMemory + 1:
    case HighMemoryAgain + 1: return uint8_t(high >> 8);
    default:
        Report(CallerPlace() + " read register " + Hex(clock_register) + " of the PC's clock chip (CMOS), which neo3x does not have; it got 0");
        return 0;
    }
}

// The instruction at a fault, if it is an IN or OUT of AL with a port that is known here
bool Kernel::ServePort(const Event &event)
{
    constexpr unsigned GeneralProtection = 13;
    constexpr uint8_t InByte = 0xe4, OutByte = 0xe6, InByDx = 0xec, OutByDx = 0xee;
    Registers &r = guest.cpu.registers;
    const uint8_t *const code = guest.At(FarPointer(r.cs, r.ip()), 2);
    if (event.kind != Event::Exception || event.number != GeneralProtection || event.error || !code)
        return false;
    const bool has_number = code[0] == InByte || code[0] == OutByte, writes = code[0] == OutByte || code[0] == OutByDx;
    if (!has_number && code[0] != InByDx && code[0] != OutByDx)
        return false;
    switch (has_number ? code[1] : r.dx())
    {
    case FirstController: // the end of an interrupt
    case SecondController:
    case CoprocessorLatch:
        if (!writes)
            return false;
        break;
    case ClockRegister:
        if (!writes)
            return false;
        clock_register = uint8_t(r.ax()) & 0x7f; // bit 7 is for something else
        break;
    case ClockValue:
        if (writes)
            return false;
        Registers::Low(r.eax, uint16_t((r.ax() & 0xff00) | ReadClockChip()));
        break;
    default:
        return false;
    }
    r.eip = uint16_t(r.ip() + (has_number ? 2 : 1));
    return true;
}

} // namespace neo3x
