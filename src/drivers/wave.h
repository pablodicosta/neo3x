// SPDX-License-Identifier: GPL-2.0-or-later
// The device for wave output, as MMSYSTEM's driver sees it: which blocks the
// program has given, and whom to tell about them. The player makes the sound.
#pragma once
#include <cstdint>
#include <deque>
#include <memory>
#include "drivers/sound_client.h"
#include "sound/format.h"
#include "sound/player.h"

namespace neo3x
{

class Drivers;

class WaveOut
{
  public:
    explicit WaveOut(Drivers &owner) : drivers(owner) {}

    // wodMessage: the messages that MMSYSTEM sends for a device
    uint32_t Message(uint16_t message, uint32_t first, uint32_t second);
    // Tells the program about the blocks that are done.
    void Run();
    bool AnyPlays() const { return !blocks.empty(); }

    const std::shared_ptr<Player> player = std::make_shared<Player>();

  private:
    uint32_t Open(uint32_t place, uint32_t flags);
    uint32_t Write(uint32_t header);
    void EndFirst(bool interrupting);

    Drivers &drivers;
    SoundClient client;
    SoundFormat format;
    uint32_t volume = 0xffffffff;
    std::deque<uint32_t> blocks; // the places of their headers
};

} // namespace neo3x
