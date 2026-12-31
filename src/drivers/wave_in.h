// SPDX-License-Identifier: GPL-2.0-or-later
// The device for recording, as MMSYSTEM's driver sees it: the buffers that the
// program has given, which are filled one after the other.
#pragma once
#include <cstdint>
#include <deque>
#include <memory>
#include <utility>
#include "drivers/sound_client.h"
#include "sound/format.h"
#include "sound/recorder.h"

namespace neo3x
{

class Drivers;

class WaveIn
{
  public:
    WaveIn(Drivers &owner, std::shared_ptr<Recorder> shared) : recorder(std::move(shared)), drivers(owner) {}

    // widMessage
    uint32_t Message(uint16_t message, uint32_t first, uint32_t second);
    // Puts what the host has heard into the buffers, and tells the program.
    void Run(bool interrupting);
    bool IsRecording() const { return recording; }

    const std::shared_ptr<Recorder> recorder;

  private:
    uint32_t Open(uint32_t place, uint32_t flags);
    void Stop();
    void EndFirst(bool interrupting);

    Drivers &drivers;
    SoundClient client;
    SoundFormat format;
    bool recording = false;
    std::deque<uint32_t> buffers; // the places of their headers
    uint32_t filled = 0;          // bytes of the first one
    uint64_t position = 0;
};

} // namespace neo3x
