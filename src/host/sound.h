// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <memory>
#include <string>
#include "sound/player.h"
#include "sound/recorder.h"

namespace neo3x
{

// Lets the host play what the player makes, from the first sound on. With a file
// it is written there as a .WAV instead; `silent`: it is heard by nobody, but takes
// its time. False if the file cannot be written; the reason is in errno.
bool StartSound(const std::shared_ptr<Player> &player, const std::string &file, bool silent);

// Lets the recorder hear the host's microphone, which is open only while a program
// records. With a file it hears that instead, or, `silent`, nothing at all. False if the file
// cannot be read, with the reason.
bool StartMicrophone(const std::shared_ptr<Recorder> &recorder, const std::string &file, bool silent, std::string &error);

} // namespace neo3x
