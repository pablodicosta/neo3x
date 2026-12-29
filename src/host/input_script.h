// SPDX-License-Identifier: GPL-2.0-or-later
// Keys and mouse movements from a file, for tests: one command a line.
//
//   keys 1E 9E E048 E0C8   scan codes in hexadecimal (set 1); 80h more is the
//                          release, E0 before one an extended key
//   mouse 5 -3             moved to the right and down, in steps of the mouse
//   buttons 1              those that are down now: 1 left, 2 right, 3 both
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "drivers/input.h"

namespace neo3x
{

// The events of a line; false with the reason if it says nothing known.
bool ParseInput(const std::string &line, std::vector<InputEvent> &events, std::string &error);

// Reads the file ("-": standard input) in a thread of its own, line by line as
// they come, so that a program at the other end of a pipe can wait in between.
// False if there is no such file.
bool ReadInputScript(const std::string &path, const std::shared_ptr<InputQueue> &input);

} // namespace neo3x
