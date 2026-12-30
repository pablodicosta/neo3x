// SPDX-License-Identifier: GPL-2.0-or-later
#include "drivers/drivers.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <utility>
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
constexpr unsigned TimesWithoutInput = 1000; // far more than USER needs to draw a box
constexpr uint32_t DirectionFlag = 0x400;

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
    kernel.dos.SetTicks();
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
        kernel.dos.CountTick();
        timers.Tick(*this);
    }
    // What comes before Windows has started waits.
    if (serving_input || !TakesInput())
        return;
    const Entered entered(serving_input);
    for (InputEvent event; input->Take(event);)
    {
        EndAsking();
        if (event.kind == InputEvent::Key)
            keyboard.Key(*this, event.code);
        else
            mouse.Event(*this, event);
    }
}

bool Drivers::CanInterrupt() const
{
    return timers.AnyRuns() || (input->IsOpen() && TakesInput());
}

void Drivers::Wait()
{
    input->WaitUntil(next_tick);
    Interrupt();
}

void Drivers::AskedForInput()
{
    if (!kernel.locked_task || serving_input || !kernel.guest.cpu.interrupts_enabled || ++asked < TimesWithoutInput)
        return;
    if (asked == TimesWithoutInput)
        input->SetResting(true);
    Wait();
}

void Drivers::EndAsking()
{
    if (std::exchange(asked, 0) >= TimesWithoutInput)
        input->SetResting(false);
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
