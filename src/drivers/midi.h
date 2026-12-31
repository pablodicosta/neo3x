// SPDX-License-Identifier: GPL-2.0-or-later
// The device for MIDI output, as MMSYSTEM's driver sees it. The player has a
// synthesizer for it, so all that comes is played at once.
#pragma once
#include <cstdint>
#include <memory>
#include <utility>
#include "drivers/sound_client.h"
#include "sound/player.h"

namespace neo3x
{

class Drivers;

class MidiOut
{
  public:
    MidiOut(Drivers &owner, std::shared_ptr<Player> shared) : drivers(owner), player(std::move(shared)) {}
    // modMessage
    uint32_t Message(uint16_t message, uint32_t first, uint32_t second);

  private:
    uint32_t Open(uint32_t place, uint32_t flags);
    uint32_t PlayBlock(uint32_t place) const;

    Drivers &drivers;
    std::shared_ptr<Player> player;
    SoundClient client;
    uint32_t volume = 0xffffffff;
};

} // namespace neo3x
