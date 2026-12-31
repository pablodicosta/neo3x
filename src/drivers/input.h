// SPDX-License-Identifier: GPL-2.0-or-later
// What the user does with the keyboard, the mouse and the joystick, on its way from the
// host's thread that finds out to the guest's, where the drivers tell Windows.
#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>

namespace neo3x
{

struct InputEvent
{
    enum Kind
    {
        Key,     // code
        Move,    // x, y: how far
        Place,   // x, y: where the pointer is now, in pixels of the screen
        Buttons, // code: those that are down now
        Stick,   // of the joystick x, y, z: where it is, 0 in the middle; code: its buttons, and Connected
    } kind = Key;
    // Of a key: its scan code (set 1), with these bits
    static constexpr uint16_t Released = 0x80, Extended = 0x100;
    // Of the buttons
    static constexpr uint16_t Left = 1, Right = 2;
    static constexpr uint16_t Connected = 0x8000;
    uint16_t code = 0;
    int16_t x = 0, y = 0, z = 0; // to the right and down
};

// May be used from any thread.
class InputQueue
{
  public:
    using Clock = std::chrono::steady_clock;

    void Put(const InputEvent &event);
    bool Take(InputEvent &event);
    // Whether anyone may still put something in
    void SetOpen(bool open);
    bool IsOpen() const;
    // Until there is an event or nobody can send one any more, but no longer than to that time
    void WaitUntil(Clock::time_point time);
    // Something else is to be served: ends the waiting.
    void Wake();
    // The guest's thread says whether it has nothing to do.
    void SetResting(bool now);
    // Until all events are taken, and it had nothing to do for this time
    void AwaitRest(std::chrono::milliseconds time);
    // Called for each new event, in the thread that puts it in
    void Notify(std::function<void()> function);

  private:
    mutable std::mutex mutex;
    std::condition_variable changed;
    std::deque<InputEvent> events;
    std::function<void()> notify;
    bool is_open = false, resting = false, woken = false;
    Clock::time_point resting_since;
};

} // namespace neo3x
