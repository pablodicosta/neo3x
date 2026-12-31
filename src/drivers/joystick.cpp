// SPDX-License-Identifier: GPL-2.0-or-later
// docs/DRIVERS.md, "Joystick", describes the messages.
#include "drivers/joystick.h"
#include <cstdint>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "drivers/drivers.h"
#include "drivers/input.h"
#include "drivers/sound_client.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

enum Message : uint16_t
{
    CountDevices = 0x801, Capabilities, GetPosition = 0x901, SetCalibration
};
constexpr uint32_t BadParameter = 165, Unplugged = 167;
constexpr uint16_t Buttons = 4;

std::vector<uint8_t> TellCapabilities()
{
    std::vector<uint8_t> all = SoundCapabilities("neo3x joystick", 54);
    // The name is where the devices for sound have their version.
    all.erase(all.begin() + 4, all.begin() + 6);
    all.resize(54);
    constexpr unsigned Ranges = 36, ButtonCount = 48, ShortestPeriod = 50, LongestPeriod = 52;
    for (unsigned axis = 0; axis < 3; ++axis)
        Store16(&all[Ranges + axis * 4 + 2], 0xffff); // from 0
    Store16(&all[ButtonCount], Buttons);
    Store16(&all[ShortestPeriod], 10);
    Store16(&all[LongestPeriod], 1000);
    return all;
}

} // namespace

bool Joystick::IsMessage(uint16_t message) { return message >= CountDevices && message <= SetCalibration; }

uint32_t Joystick::Message(const Drivers &drivers, uint16_t message, uint32_t first, uint32_t second) const
{
    const Guest &guest = drivers.kernel.guest;
    switch (message)
    {
    case CountDevices:
        return 1;
    case Capabilities:
        return GiveCapabilities(guest, first, TellCapabilities(), second) ? BadParameter : 0;
    case GetPosition:
    {
        uint8_t *const place = guest.At(first, 8);
        if (!place)
            return BadParameter;
        if (!(state.code & InputEvent::Connected))
            return Unplugged;
        constexpr int Middle = 0x8000;
        Store16(place, uint16_t(state.x + Middle));
        Store16(place + 2, uint16_t(state.y + Middle));
        Store16(place + 4, uint16_t(state.z + Middle));
        Store16(place + 6, state.code & ((1U << Buttons) - 1));
        return 0;
    }
    default: // calibration: the host has done it
        return 0;
    }
}

} // namespace neo3x
