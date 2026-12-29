// SPDX-License-Identifier: GPL-2.0-or-later
// What the user does with the keyboard and the mouse, on its way from the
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
        Move,    // x, y
        Buttons, // code: those that are down now
    } kind = Key;
    // Of a key: its scan code (set 1), with these bits
    static constexpr uint16_t Released = 0x80, Extended = 0x100;
    // Of the buttons
    static constexpr uint16_t Left = 1, Right = 2;
    uint16_t code = 0;
    int16_t x = 0, y = 0; // to the right and down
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
    // Called for each new event, in the thread that puts it in
    void Notify(std::function<void()> function);

  private:
    mutable std::mutex mutex;
    std::condition_variable changed;
    std::deque<InputEvent> events;
    std::function<void()> notify;
    bool is_open = false;
};

} // namespace neo3x
