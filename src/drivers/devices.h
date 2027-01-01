// SPDX-License-Identifier: GPL-2.0-or-later
// What connects Windows with the host: what it shows, what is heard, and what the user
// does. It stays when Windows starts again.
#pragma once
#include <memory>
#include "drivers/input.h"
#include "drivers/screen.h"
#include "sound/player.h"
#include "sound/recorder.h"

namespace neo3x
{

struct Devices
{
    std::shared_ptr<InputQueue> input = std::make_shared<InputQueue>();
    std::shared_ptr<Screen> screen = std::make_shared<Screen>();
    std::shared_ptr<Player> player = std::make_shared<Player>();
    std::shared_ptr<Recorder> recorder = std::make_shared<Recorder>();
    bool network = false; // whether programs may use the host's
};

} // namespace neo3x
