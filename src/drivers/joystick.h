// SPDX-License-Identifier: GPL-2.0-or-later
// The joystick, as MMSYSTEM's driver sees it: one, with three axes and four buttons
#pragma once
#include <cstdint>
#include "drivers/input.h"

namespace neo3x
{

class Drivers;

class Joystick
{
  public:
    void Event(const InputEvent &event) { state = event; }
    // MMSYSTEM's messages for the driver
    uint32_t Message(const Drivers &drivers, uint16_t message, uint32_t first, uint32_t second) const;
    static bool IsMessage(uint16_t message);

  private:
    InputEvent state; // not connected until one comes
};

} // namespace neo3x
