// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/recorder.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>
#include "sound/format.h"

namespace neo3x
{

void Recorder::Start(const SoundFormat &format) { Change(true, format); }

void Recorder::Stop() { Change(false, {}); }

void Recorder::Change(bool wanted, const SoundFormat &format)
{
    const std::lock_guard lock(mutex);
    order = {wanted, format, order.number + 1};
    heard.clear();
    changed.notify_all();
}

std::vector<uint8_t> Recorder::Take()
{
    const std::lock_guard lock(mutex);
    return std::exchange(heard, {});
}

Recorder::Order Recorder::AwaitAfter(unsigned number)
{
    std::unique_lock lock(mutex);
    changed.wait(lock, [&] { return order.number != number; });
    return order;
}

bool Recorder::IsStill(unsigned number) const
{
    const std::lock_guard lock(mutex);
    return order.number == number;
}

void Recorder::Give(const uint8_t *bytes, size_t count)
{
    std::function<void()> tell;
    {
        const std::lock_guard lock(mutex);
        if (!order.wanted)
            return;
        heard.insert(heard.end(), bytes, bytes + count);
        tell = on_sound;
    }
    if (tell)
        tell();
}

void Recorder::Notify(std::function<void()> function)
{
    const std::lock_guard lock(mutex);
    on_sound = std::move(function);
}

} // namespace neo3x
