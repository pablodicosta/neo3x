// SPDX-License-Identifier: GPL-2.0-or-later
// neo3x's own drivers: SYSTEM, KEYBOARD, MOUSE, DISPLAY, SOUND, COMM and
// TIMER, in place of the files *.DRV. docs/DRIVERS.md says what USER and GDI expect of
// them.
//
// What a PC's hardware does with interrupts happens here between two
// instructions of 16-bit code: Interrupt() calls the functions that USER gave
// to the drivers.
#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include "cpu/native_cpu.h"
#include "drivers/cd_rom.h"
#include "drivers/devices.h"
#include "drivers/display.h"
#include "drivers/input.h"
#include "drivers/joystick.h"
#include "drivers/midi.h"
#include "drivers/wave.h"
#include "drivers/wave_in.h"
#include "kernel/exports.h"
#include "winsock/winsock.h"

namespace neo3x
{

class Drivers;

// Says that a function is at work, until the end of the block.
class Entered
{
  public:
    explicit Entered(bool &mark) : at_work(mark) { at_work = true; }
    ~Entered() { at_work = false; }
    Entered(const Entered &) = delete;
    Entered &operator=(const Entered &) = delete;

  private:
    bool &at_work;
};

// SYSTEM's timers (system.cpp)
class Timers
{
  public:
    static constexpr unsigned TickMicroseconds = 54925; // of a PC: 18.2 a second

    // A handle, or 0 when there is no place left
    uint16_t Create(uint16_t milliseconds, uint32_t procedure);
    // 0, or the handle if there is no such timer
    uint16_t Kill(uint16_t handle);
    void Tick(Drivers &drivers);
    uint32_t Milliseconds() const { return uint32_t(ticks * TickMicroseconds / 1000); }
    bool AnyRuns() const;

    bool enabled = false;

  private:
    static constexpr unsigned FirstHandle = 0x18, HandleDistance = 8;
    struct Timer
    {
        uint32_t procedure = 0; // 0: free
        unsigned period = 0, left = 0; // in ticks
    };
    std::array<Timer, 8> timers;
    uint64_t ticks = 0; // while enabled
    bool calling = false;
};

// TIMER's events: functions called after a time, once or again and again (timer.cpp)
class TimerEvents
{
  public:
    using Clock = InputQueue::Clock;
    struct Event
    {
        uint16_t number = 0; // 0: free
        uint32_t function = 0, user = 0;
        std::chrono::milliseconds period = {};
        bool again = false;
        Clock::time_point due;
    };
    // Its number, or 0: without a time, or if so many run already
    uint16_t Set(Event event, size_t most);
    bool End(uint16_t number);
    bool AnyRuns() const;
    Clock::time_point Next() const;
    // Calls the functions of those that are due, each once.
    void Run(Drivers &drivers);

  private:
    std::array<Event, 15> events;
    unsigned sequence = 0;
    bool calling = false;
};

// KEYBOARD (keyboard.cpp; its tables are in keyboard_layout.cpp)
class Keyboard
{
  public:
    void Enable(uint32_t function) { procedure = function; }
    bool Enabled() const { return procedure; }
    void Key(Drivers &drivers, uint16_t code);

  private:
    void Tell(Drivers &drivers, uint8_t key, uint16_t code, bool released) const;
    void TellShift(Drivers &drivers, bool released) const;

    uint32_t procedure = 0; // USER's: AX the key, BX its scan code
    std::array<bool, 0x200> down = {}; // by scan code, with Extended
    uint16_t without_shift = 0;        // the key for which Shift seems released
};

// MOUSE (mouse.cpp)
class Mouse
{
  public:
    void Enable(uint32_t function) { procedure = function; }
    bool Enabled() const { return procedure; }
    void Event(Drivers &drivers, const InputEvent &event);

  private:
    uint32_t procedure = 0; // USER's: AX what happened, BX and CX how far it moved
    uint16_t buttons = 0;
};

class Drivers
{
  public:
    Drivers(Kernel &owner, const Devices &devices);
    ~Drivers();
    Drivers(const Drivers &) = delete;
    Drivers &operator=(const Drivers &) = delete;

    // Makes the modules, and starts the clock.
    bool Start(std::string &error);

    // Calls the functions for all that is due. Only while the guest has
    // interrupts on.
    void Interrupt();
    // Has the guest interrupted when the next one is due.
    void Schedule();
    // Whether anything can still call one of them
    bool CanInterrupt() const;
    // Whether Windows, or a program without it, has turned on the keyboard or the mouse
    bool TakesInput() const { return keyboard.Enabled() || mouse.Enabled(); }
    // Waits until something is due, or may be, and serves it.
    void Wait();
    // While USER shows a system modal box, it locks the task and asks for input
    // without end. AskedForInput waits when that has brought none many times.
    void AskedForInput();
    void EndAsking();

    // These call a function as an interrupt does: on a stack of its own, and the
    // program that runs finds all as it was.
    void TellAtTimer(uint32_t function, const Registers &registers) const;
    void TellOfEvent(const TimerEvents::Event &event) const;
    // The place of a function in MMSYSTEM, or 0 if that is not loaded
    uint32_t MmsystemFunction(unsigned ordinal) const;
    // MMSYSTEM's DriverCallback, which tells the program; as an interrupt or not
    void TellOfSound(std::initializer_list<uint16_t> arguments, bool interrupting) const;
    void TellOfInput(uint32_t function, const Registers &registers) const;
    // Calls a function of USER that an interrupt may call, as PostMessage; 0 without USER
    uint16_t AskUser(unsigned ordinal, std::initializer_list<uint16_t> arguments) const;

    Kernel &kernel;
    const std::shared_ptr<InputQueue> input;
    Timers timers;
    TimerEvents events;
    WaveOut wave_out;
    MidiOut midi_out{*this, wave_out.player};
    WaveIn wave_in;
    CdRom cd_rom{kernel, wave_out.player};
    Joystick joystick;
    Keyboard keyboard;
    Mouse mouse;
    Display display;
    Winsock winsock;

  private:
    using Clock = InputQueue::Clock;
    bool TickIsDue();
    Clock::time_point NextDue() const { return std::min(next_tick, events.Next()); }

    Clock::time_point next_tick;
    unsigned asked = 0; // times, since the last input
    bool serving_input = false, telling_of_sound = false;
};

// The functions of the modules
void AddSystemDriver(Exports &table);
void AddKeyboardDriver(Exports &table);
void AddMouseDriver(Exports &table);
void AddDisplayDriver(Exports &table);
void AddSoundDriver(Exports &table);
uint16_t DoBeep(Kernel &kernel, uint16_t kind); // SOUND's
void AddCommDriver(Exports &table);
void AddTimerDriver(Exports &table);
void AddMultimediaDriver(Exports &table);
std::chrono::microseconds SinceStartOfWindows();
uint32_t Milliseconds(); // the same, as TIMER tells them

} // namespace neo3x
