// SPDX-License-Identifier: GPL-2.0-or-later
#include "drivers/drivers.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include "cpu/native_cpu.h"
#include "drivers/devices.h"
#include "drivers/input.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"
#include "kernel/module.h"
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

uint32_t Interrupting(Kernel &kernel, uint32_t function, Registers registers, Kernel::InterruptLevel level,
                  std::initializer_list<uint16_t> arguments = {})
{
    kernel.UseInterruptStack(registers, level);
    registers.ds = registers.es = registers.ss;
    registers.eflags &= ~DirectionFlag;
    const uint32_t result = kernel.CallGuest(function, registers, arguments);
    kernel.guest.cpu.interrupts_enabled = true;
    return result;
}

} // namespace

Drivers::Drivers(Kernel &owner, const Devices &devices)
    : kernel(owner), input(devices.input), wave_out(*this, devices), wave_in(*this, devices.recorder), display(devices.screen),
      winsock(owner, devices.network)
{
}

Drivers::~Drivers()
{
    input->Notify({});
    wave_out.player->Notify({});
    wave_in.recorder->Notify({});
    // As when a PC starts again: silence, and what was typed before counts no more.
    wave_out.player->Reset();
    wave_out.player->EndMidi();
    wave_out.player->cd.Play(0, 0, {});
    wave_in.recorder->Stop();
    for (InputEvent event; input->Take(event);)
        ;
}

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
    // MMSYSTEM loads these.
    kernel.ReplaceFile("TIMER", path_of("drivers", "timer", "TIMER.DRV"), AddTimerDriver);
    constexpr const char *Multimedia = "NEO3X.DRV";
    kernel.ReplaceFile("NEO3X", std::string(Kernel::SystemDirectory) + "\\" + Multimedia, AddMultimediaDriver);
    for (const char *const kind : {"wave", "midi", "joystick"})
        kernel.settings->Assume("drivers", kind, Multimedia);
    kernel.dos.SetTicks();
    next_tick = Clock::now() + Tick;
    Schedule();
    input->Notify([this] { kernel.guest.cpu.Break(); });
    const auto interrupt = [this] {
        input->Wake();
        kernel.guest.cpu.Break();
    };
    wave_out.player->Notify(interrupt);
    wave_in.recorder->Notify(interrupt);
    winsock.Notify(interrupt);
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
    return true;
}

void Drivers::Schedule()
{
    kernel.guest.cpu.BreakIn(std::max<std::chrono::nanoseconds>(NextDue() - Clock::now(), LeastPause));
}

void Drivers::Interrupt()
{
    const bool tick = TickIsDue();
    Schedule();
    events.Run(*this);
    if (tick)
    {
        kernel.dos.CountTick();
        timers.Tick(*this);
    }
    if (!telling_of_sound)
    {
        const Entered entered(telling_of_sound);
        wave_out.Run();
        wave_in.Run(true);
    }
    winsock.Run();
    // What comes before Windows has started waits.
    if (serving_input || !TakesInput())
        return;
    const Entered entered(serving_input);
    for (InputEvent event; input->Take(event);)
    {
        EndAsking();
        if (event.kind == InputEvent::Key)
            keyboard.Key(*this, event.code);
        else if (event.kind == InputEvent::Stick)
            joystick.Event(event);
        else
            mouse.Event(*this, event);
    }
}

bool Drivers::CanInterrupt() const
{
    return timers.AnyRuns() || events.AnyRuns() || wave_out.AnyPlays() || wave_in.IsRecording() || winsock.AnyWaits() || (input->IsOpen() && TakesInput());
}

void Drivers::Wait()
{
    input->WaitUntil(NextDue());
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

void Drivers::TellOfEvent(const TimerEvents::Event &event) const
{
    Interrupting(kernel, event.function, kernel.guest.cpu.registers, Kernel::EventLevel,
                 {event.number, 0, uint16_t(event.user >> 16), uint16_t(event.user), 0, 0, 0, 0});
}

uint32_t Drivers::MmsystemFunction(unsigned ordinal) const
{
    const Module *const mmsystem = kernel.FindModule("MMSYSTEM");
    return mmsystem ? kernel.EntryPoint(*mmsystem, ordinal) : 0;
}

void Drivers::TellOfSound(std::initializer_list<uint16_t> arguments, bool interrupting) const
{
    constexpr unsigned DriverCallback = 31;
    const uint32_t function = MmsystemFunction(DriverCallback);
    if (function && interrupting)
        Interrupting(kernel, function, kernel.guest.cpu.registers, Kernel::SoundLevel, arguments);
    else if (function)
        kernel.CallGuest(function, kernel.guest.cpu.registers, arguments);
}

void Drivers::TellOfInput(uint32_t function, const Registers &registers) const
{
    Interrupting(kernel, function, registers, Kernel::InputLevel);
}

uint16_t Drivers::AskUser(unsigned ordinal, std::initializer_list<uint16_t> arguments) const
{
    const Module *const user = kernel.FindModule("USER");
    const uint32_t function = user ? kernel.EntryPoint(*user, ordinal) : 0;
    return function ? uint16_t(Interrupting(kernel, function, kernel.guest.cpu.registers, Kernel::NetworkLevel, arguments)) : uint16_t(0);
}

} // namespace neo3x
