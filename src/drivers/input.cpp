// SPDX-License-Identifier: GPL-2.0-or-later
#include "drivers/input.h"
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
    changed.wait_until(lock, time, [&] { return !events.empty() || is_open != was_open; });
}

void InputQueue::Notify(std::function<void()> function)
{
    const std::lock_guard lock(mutex);
    notify = std::move(function);
}

} // namespace neo3x
