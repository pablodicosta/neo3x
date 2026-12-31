// SPDX-License-Identifier: GPL-2.0-or-later
// What the host hears for a program that records. The host listens only while one
// does, from a thread of its own.
#pragma once
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>
#include "sound/format.h"

namespace neo3x
{

class Recorder
{
  public:
    void Start(const SoundFormat &format);
    void Stop();
    // All that has come since the last question
    std::vector<uint8_t> Take();

    struct Order
    {
        bool wanted = false;
        SoundFormat format;
        unsigned number = 0; // grows with each start and stop
    };
    // The host's: waits for the order after the one with this number.
    Order AwaitAfter(unsigned number);
    bool IsStill(unsigned number) const;
    void Give(const uint8_t *bytes, size_t count);
    // Called in the host's thread when something has come
    void Notify(std::function<void()> function);

  private:
    void Change(bool wanted, const SoundFormat &format);

    mutable std::mutex mutex;
    std::condition_variable changed;
    Order order;
    std::vector<uint8_t> heard;
    std::function<void()> on_sound;
};

} // namespace neo3x
