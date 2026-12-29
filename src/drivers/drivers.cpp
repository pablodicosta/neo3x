// SPDX-License-Identifier: GPL-2.0-or-later
#include "drivers/drivers.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <string>
#include "cpu/bytes.h"
#include "cpu/native_cpu.h"
#include "drivers/input.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"
#include "kernel/profile.h"
#include "kernel/strings.h"

namespace neo3x
{

namespace
{

using namespace std::chrono_literals;

constexpr std::chrono::nanoseconds Tick = std::chrono::microseconds(Timers::TickMicroseconds);
constexpr auto LeastPause = 1ms;   // between two ticks when the first came late
constexpr auto MostToMakeUp = 1s;  // the ticks of a longer time are lost, as on a PC
constexpr uint32_t BiosTicks = 0x46c;
constexpr uint32_t TicksOfDay = 0x1800b0;
constexpr uint32_t DirectionFlag = 0x400;

// The ticks since midnight
uint32_t TicksNow()
{
    const std::time_t now = std::time(nullptr);
    std::tm local = {};
    localtime_r(&now, &local);
    return uint32_t(uint64_t(local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec) * TicksOfDay / 86400);
}

void Interrupting(Kernel &kernel, uint32_t function, Registers registers, Kernel::InterruptLevel level)
{
    kernel.UseInterruptStack(registers, level);
    registers.ds = registers.es = registers.ss;
    registers.eflags &= ~DirectionFlag;
    kernel.CallGuest(function, registers, {});
    kernel.guest.cpu.interrupts_enabled = true;
}

} // namespace

Drivers::Drivers(Kernel &owner) : kernel(owner) {}

Drivers::~Drivers() { input->Notify({}); }

bool Drivers::Start(std::string &error)
{
    // In the order in which Windows loads them; the files are only names here.
    static constexpr struct
    {
        const char *name, *setting, *file;
        void (*add)(Exports &);
    } drivers[] = {{"SYSTEM", "system.drv", "SYSTEM.DRV", AddSystemDriver},
                   {"KEYBOARD", "keyboard.drv", "KEYBOARD.DRV", AddKeyboardDriver},
                   {"MOUSE", "mouse.drv", "MOUSE.DRV", AddMouseDriver},
                   {"DISPLAY", "display.drv", "VGA.DRV", AddDisplayDriver},
                   {"SOUND", "sound.drv", "MMSOUND.DRV", AddSoundDriver},
                   {"COMM", "comm.drv", "COMM.DRV", AddCommDriver}};
    const auto path_of = [this](const char *section, const char *setting, const char *file) {
        return std::string(Kernel::SystemDirectory) + "\\" + UpperText(kernel.SystemSetting(section, setting, file));
    };
    for (const auto &[name, setting, file, add] : drivers)
    {
        const std::string path = path_of("boot", setting, file);
        // The display driver's file has the pictures of the desktop's parts:
        // arrows, buttons, mouse pointers.
        if (!kernel.AddBuiltIn(name, path, add == AddDisplayDriver, add))
        {
            error = std::string("there is no memory for neo3x's own ") + name;
            return false;
        }
    }
    // MMSYSTEM loads this one.
    kernel.ReplaceFile("TIMER", path_of("drivers", "timer", "TIMER.DRV"), AddTimerDriver);
    Store32(kernel.guest.memory.At(BiosTicks), TicksNow());
    next_tick = Clock::now() + Tick;
    kernel.guest.cpu.BreakIn(Tick);
    input->Notify([this] { kernel.guest.cpu.Break(); });
    return true;
}

bool Drivers::TickIsDue()
{
    const auto now = Clock::now();
    if (now < next_tick)
        return false;
    next_tick += Tick;
    if (now - next_tick > MostToMakeUp)
        next_tick = now + Tick;
    kernel.guest.cpu.BreakIn(std::max<std::chrono::nanoseconds>(next_tick - now, LeastPause));
    return true;
}

void Drivers::Interrupt()
{
    if (TickIsDue())
    {
        uint8_t *const count = kernel.guest.memory.At(BiosTicks);
        Store32(count, (Load32(count) + 1) % TicksOfDay);
        timers.Tick(*this);
    }
    if (serving_input)
        return;
    const Entered entered(serving_input);
    for (InputEvent event; input->Take(event);)
        if (event.kind == InputEvent::Key)
            keyboard.Key(*this, event.code);
        else
            mouse.Event(*this, event);
}

bool Drivers::CanInterrupt() const
{
    return timers.AnyRuns() || (input->IsOpen() && (keyboard.Enabled() || mouse.Enabled()));
}

void Drivers::Wait()
{
    input->WaitUntil(next_tick);
    Interrupt();
}

void Drivers::TellAtTimer(uint32_t function, const Registers &registers) const
{
    Interrupting(kernel, function, registers, Kernel::TimerLevel);
}

void Drivers::TellOfInput(uint32_t function, const Registers &registers) const
{
    Interrupting(kernel, function, registers, Kernel::InputLevel);
}

} // namespace neo3x
