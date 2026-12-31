// SPDX-License-Identifier: GPL-2.0-or-later
#include "drivers/input.h"
#include <chrono>
#include <functional>
#include <mutex>
#include <utility>

namespace neo3x
{

void InputQueue::Put(const InputEvent &event)
{
    const std::lock_guard lock(mutex);
    events.push_back(event);
    changed.notify_all();
    if (notify)
        notify();
}

bool InputQueue::Take(InputEvent &event)
{
    const std::lock_guard lock(mutex);
    if (events.empty())
        return false;
    event = events.front();
    events.pop_front();
    resting_since = Clock::now();
    return true;
}

void InputQueue::SetOpen(bool open)
{
    const std::lock_guard lock(mutex);
    is_open = open;
    changed.notify_all();
}

bool InputQueue::IsOpen() const
{
    const std::lock_guard lock(mutex);
    return is_open || !events.empty();
}

void InputQueue::WaitUntil(Clock::time_point time)
{
    std::unique_lock lock(mutex);
    const bool was_open = is_open;
    changed.wait_until(lock, time, [&] { return !events.empty() || is_open != was_open || woken; });
    woken = false;
}

void InputQueue::Wake()
{
    const std::lock_guard lock(mutex);
    woken = true;
    changed.notify_all();
}

void InputQueue::SetResting(bool now)
{
    const std::lock_guard lock(mutex);
    resting = now;
    resting_since = Clock::now();
    changed.notify_all();
}

void InputQueue::AwaitRest(std::chrono::milliseconds time)
{
    std::unique_lock lock(mutex);
    while (!resting || !events.empty() || Clock::now() < resting_since + time)
        if (resting && events.empty())
            changed.wait_until(lock, resting_since + time);
        else
            changed.wait(lock);
}

void InputQueue::Notify(std::function<void()> function)
{
    const std::lock_guard lock(mutex);
    notify = std::move(function);
}

} // namespace neo3x
