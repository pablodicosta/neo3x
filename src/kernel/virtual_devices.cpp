// SPDX-License-Identifier: GPL-2.0-or-later
// 386 Enhanced mode, as programs see it. On the original, WIN386 and its virtual device drivers (VxDs) lie
// below Windows then; here it is Linux. What is left of them is what a program can ask: INT 2Fh 16xxh, and the
// functions that some drivers have for programs. What the original answers is in the program `whatmode`.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include "cpu/bytes.h"
#include "cpu/native_cpu.h"
#include "drivers/drivers.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

// What a driver does when it is asked for a function that it does not have
enum class Unknown
{
    Carry,
    CarryAndOnes, // all bits of EAX
    Nothing,
    Zero, // in EAX
};

enum class Answer
{
    Done,
    Refused, // a known function that cannot do it: carry, and all registers as they were
    NotKnown,
};

struct Device
{
    uint16_t number;
    const char *name;
    uint16_t version; // its function 0; none: 0
    Unknown unknown;
    Answer (*serve)(Kernel &, uint16_t function) = nullptr;
    bool number_in_dx = false; // in place of AX
};

// The clock counts since Windows started.
Answer ServeClock(Kernel &kernel, uint16_t function)
{
    enum : uint16_t
    {
        Ticks = 0x100, // of the PC's clock chip
        SinceStart = 0x101,
        OfThisMachine = 0x102, // while it ran: there is only this one
    };
    Registers &r = kernel.guest.cpu.registers;
    if (function == Ticks)
    {
        constexpr uint64_t TicksPerSecond = 1193182, MicrosecondsPerSecond = 1000000;
        const uint64_t ticks = uint64_t(SinceStartOfWindows().count()) * TicksPerSecond / MicrosecondsPerSecond;
        r.eax = uint32_t(ticks);
        r.edx = uint32_t(ticks >> 32);
    }
    else if (function == SinceStart || function == OfThisMachine)
        r.eax = Milliseconds();
    else
        return Answer::NotKnown;
    return Answer::Done;
}

// The file that memory is swapped to. Linux does that itself: the file is not there, and has no size.
Answer ServePaging(Kernel &kernel, uint16_t function)
{
    enum : uint16_t
    {
        TellFile = 1,
        DeleteAtExit = 2, // a permanent one
        TellSize = 3,
    };
    constexpr uint16_t ThroughDos = 1;
    constexpr unsigned LongestPath = 128;
    Registers &r = kernel.guest.cpu.registers;
    switch (function)
    {
    case TellFile: // DS:SI for the path of a temporary file, DS:DI for that of a permanent one
        if (uint8_t *const place = kernel.guest.At(FarPointer(r.ds, uint16_t(r.esi)), LongestPath))
        {
            const std::string path = kernel.SystemSetting("386Enh", "PagingFile", std::string(Kernel::WindowsDirectory) + "\\WIN386.SWP");
            std::strncpy(reinterpret_cast<char *>(place), path.c_str(), LongestPath - 1);
            Registers::Low(r.eax, ThroughDos);
            r.ecx = 0; // its largest size
            return Answer::Done;
        }
        return Answer::Refused;
    case DeleteAtExit:
        return Answer::Done;
    case TellSize:
        Registers::Low(r.eax, 0);
        Registers::Low(r.edx, 0);
        return Answer::Done;
    default:
        return Answer::NotKnown;
    }
}

// The machines of DOS programs: there is only the one of Windows itself.
Answer ServeShell(Kernel &kernel, uint16_t function)
{
    enum : uint16_t
    {
        TellShares = 1, // of the processor's time
        SetShares = 2,
        ShowThisMachine = 0x13, // USER asks for it before it shows a box for an error
        IsSwitching = 0x14,     // USER says so for Alt+Tab, and when it is over: windows of DOS programs have to wait
    };
    if (function == TellShares)
    {
        // Control Panel writes them into SYSTEM.INI. Nobody has to share here.
        unsigned in_front = 100, behind = 50, least = 20;
        std::sscanf(kernel.SystemSetting("386Enh", "WinTimeSlice", "").c_str(), "%u,%u", &in_front, &behind);
        std::sscanf(kernel.SystemSetting("386Enh", "MinTimeSlice", "").c_str(), "%u", &least);
        Registers &r = kernel.guest.cpu.registers;
        Registers::Low(r.eax, 0); // the one in front leaves some to the others
        Registers::Low(r.ebx, uint16_t(behind));
        Registers::Low(r.ecx, uint16_t(in_front));
        Registers::Low(r.esi, uint16_t(least)); // in milliseconds
        return Answer::Done;
    }
    return function == SetShares || function == ShowThisMachine || function == IsSwitching ? Answer::Done : Answer::NotKnown;
}

// The serial ports: neo3x has none.
Answer ServePorts(Kernel &kernel, uint16_t function)
{
    enum : uint16_t
    {
        WhichPorts = 1,
        TellWait = 2, // the seconds until another program may have a port, and so on: with a port in CX
        Release = 5,
    };
    if (function == WhichPorts)
        Registers::Low(kernel.guest.cpu.registers.eax, 0);
    return function == WhichPorts ? Answer::Done : function >= TellWait && function <= Release ? Answer::Refused : Answer::NotKnown;
}

// Those of Windows 3.1 that have functions for programs
constexpr Device devices[] = {
    {0x0003, "VPICD", 0x030a, Unknown::Carry},
    {0x0005, "VTD", 0x030a, Unknown::Carry, ServeClock},
    {0x0009, "REBOOT", 0, Unknown::Carry},
    {0x000a, "VDD", 0x030a, Unknown::Nothing},
    {0x000c, "VMD", 0x0300, Unknown::Carry},
    {0x000d, "VKD", 0x0200, Unknown::Carry},
    {0x000e, "VCD", 0x030a, Unknown::CarryAndOnes, ServePorts, true},
    {0x0017, "SHELL", 0x030a, Unknown::CarryAndOnes, ServeShell, true},
    {0x0021, "PAGEFILE", 0x010a, Unknown::Carry, ServePaging},
    {0x0442, "VTDAPI", 1, Unknown::Zero},
};
constexpr uint16_t Shell = 0x0017;

void Serve(Kernel &kernel, const Device &device)
{
    constexpr uint32_t ThisMachine = 0x80001000; // the original's numbers are addresses above 2 GB
    Registers &r = kernel.guest.cpu.registers;
    const uint16_t function = device.number_in_dx ? r.dx() : r.ax();
    r.eflags &= ~Registers::Carry;
    if (!function && device.version)
    {
        r.eax = device.version;
        if (device.number == Shell)
            r.ebx = ThisMachine;
        return;
    }
    const Answer answer = device.serve ? device.serve(kernel, function) : Answer::NotKnown;
    if (answer == Answer::Refused)
        r.eflags |= Registers::Carry;
    if (answer != Answer::NotKnown)
        return;
    kernel.ReportMissingFunction("the function " + Hex(function) + " of the virtual device driver " + device.name);
    if (device.unknown == Unknown::Carry || device.unknown == Unknown::CarryAndOnes)
        r.eflags |= Registers::Carry;
    if (device.unknown == Unknown::CarryAndOnes)
        r.eax = ~0U;
    if (device.unknown == Unknown::Zero)
        r.eax = 0;
}

template <size_t... I> void AddAll(Exports &table, std::index_sequence<I...>)
{
    (table.Add(0, devices[I].name, +[](Kernel &kernel) { Serve(kernel, devices[I]); }), ...);
}

} // namespace

void AddVirtualDevices(Exports &table) { AddAll(table, std::make_index_sequence<std::size(devices)>()); }

uint16_t Kernel::WinFlags() const
{
    enum : uint16_t
    {
        ProtectedMode = 0x0001,
        I486 = 0x0008,
        Standard = 0x0010,
        Enhanced = 0x0020,
        Coprocessor = 0x0400,
        Paging = 0x0800,
    };
    return uint16_t(ProtectedMode | I486 | Coprocessor | (enhanced ? Enhanced | Paging : Standard));
}

// What is asked with INT 2Fh in either mode, but for what DOS answers
void Kernel::ModeCall(Registers &r)
{
    enum : uint16_t
    {
        WhichEnhanced = 0x1600,
        RestOfTurn = 0x1680, // for the other machines
        NobodyElse = 0x1681,
        EverybodyAgain = 0x1682,
        ThisMachine = 0x1683,
        FunctionsOfDevice = 0x1684,
        IsProtectedMode = 0x1686,
        TableOfSelectors = 0x1688,
        FunctionsOfMaker = 0x168a,
        ShowMachine = 0x168b,
        ExtendedMemory = 0x4300,
        IsStandardMode = 0x4680,
    };
    const auto low = [&r](uint16_t value) { Registers::Low(r.eax, uint16_t((r.ax() & 0xff00) | value)); };
    switch (r.ax())
    {
    case IsProtectedMode:
        Registers::Low(r.eax, 0);
        return;
    case TableOfSelectors:
    case FunctionsOfMaker: // there only for the same table, which belongs to Linux here
        ReportMissingFunction("INT 2Fh function " + Hex(r.ax()) + ", for the table of all selectors,");
        return;
    case WhichEnhanced:
        if (enhanced)
            Registers::Low(r.eax, uint16_t(WindowsVersion << 8 | WindowsVersion >> 8));
        else
            low(0);
        return;
    default:
        break;
    }
    if (!enhanced)
    {
        if (r.ax() == IsStandardMode)
            Registers::Low(r.eax, 0);
        else if (r.ax() == ExtendedMemory)
        {
            low(0x80);
            r.eflags &= ~Registers::Carry;
        }
        return;
    }
    switch (r.ax())
    {
    case ThisMachine:
        Registers::Low(r.ebx, 1);
        [[fallthrough]];
    case RestOfTurn:
    case NobodyElse:
    case EverybodyAgain:
    case ShowMachine:
        low(0);
        return;
    case FunctionsOfDevice:
    {
        const auto found = device_functions.find(r.bx());
        const uint32_t function = found == device_functions.end() ? 0 : found->second;
        r.es = Selector(function);
        Registers::Low(r.edi, uint16_t(function));
        return;
    }
    default:
        return;
    }
}

void Kernel::KeepDeviceFunctions(const std::map<std::string, uint16_t> &places, uint16_t code_selector)
{
    for (const Device &device : devices)
        device_functions[device.number] = FarPointer(code_selector, places.at(device.name));
}

} // namespace neo3x
