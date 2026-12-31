// SPDX-License-Identifier: GPL-2.0-or-later
// The driver through which MMSYSTEM reaches neo3x's sound. SYSTEM.INI names none
// after Setup; Settings answers as if it named this one.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "cpu/native_cpu.h"
#include "drivers/drivers.h"
#include "drivers/joystick.h"
#include "drivers/wave.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

// What USER sends to every driver that it opens, and MMSYSTEM to that of the joystick
uint32_t DriverProc(Kernel &kernel, uint32_t, uint16_t, uint16_t message, uint32_t first, uint32_t second)
{
    if (Joystick::IsMessage(message))
        return kernel.drivers->joystick.Message(*kernel.drivers, message, first, second);
    constexpr uint16_t Load = 1, Free = 6;
    return message >= Load && message <= Free;
}

uint32_t WaveOutMessage(Kernel &kernel, uint16_t, uint16_t message, uint32_t, uint32_t first, uint32_t second)
{
    return kernel.drivers->wave_out.Message(message, first, second);
}

uint32_t WaveInMessage(Kernel &kernel, uint16_t, uint16_t message, uint32_t, uint32_t first, uint32_t second)
{
    return kernel.drivers->wave_in.Message(message, first, second);
}

uint32_t MidiOutMessage(Kernel &kernel, uint16_t, uint16_t message, uint32_t, uint32_t first, uint32_t second)
{
    return kernel.drivers->midi_out.Message(message, first, second);
}

uint16_t Wep(Kernel &, uint16_t) { return 1; }

} // namespace

// MessageBeep comes here: plays the sound that WIN.INI has for it, or that for all
// others, or beeps.
uint16_t DoBeep(Kernel &kernel, uint16_t kind)
{
    constexpr uint16_t OnlyBeep = 0xffff, AtOnceBack = 1;
    constexpr unsigned PlaySound = 2;
    static constexpr std::array<std::string_view, 5> events = {"SystemDefault", "SystemHand", "SystemQuestion", "SystemExclamation", "SystemAsterisk"};
    const uint32_t function = kind == OnlyBeep ? 0 : kernel.drivers->MmsystemFunction(PlaySound);
    Registers registers = kernel.guest.cpu.registers;
    // The name is on the program's stack while it is needed.
    constexpr uint16_t Room = 32;
    Registers::Low(registers.esp, uint16_t(registers.sp() - Room));
    const uint32_t name = FarPointer(registers.ss, registers.sp());
    const size_t event = kind >> 4 & 15;
    if (!function || !kernel.guest.WriteString(name, events[event < events.size() ? event : 0], Room) ||
        !uint16_t(kernel.CallGuest(function, registers, {registers.ss, registers.sp(), AtOnceBack})))
        kernel.drivers->wave_out.player->Beep();
    return 0;
}

void AddMultimediaDriver(Exports &table)
{
    table.Add(1, "WEP", Wep);
    table.Add(2, "DRIVERPROC", DriverProc);
    table.Add(3, "WODMESSAGE", WaveOutMessage);
    table.Add(4, "MODMESSAGE", MidiOutMessage);
    table.Add(5, "WIDMESSAGE", WaveInMessage);
}

} // namespace neo3x
