// SPDX-License-Identifier: GPL-2.0-or-later
// What a user would do, from a file, for tests: one command a line.
//
//   keys 1E 9E E048 E0C8   scan codes in hexadecimal (set 1); 80h more is the
//                          release, E0 before one an extended key
//   mouse 5 -3             moved to the right and down, in steps of the mouse
//   pointer 100 50         the pointer is at this pixel of the screen
//   buttons 1              those that are down now: 1 left, 2 right, 3 both
//   idle                   waits until Windows has nothing more to do
//   picture FILE           writes what the screen shows, as a PPM image
//   disk PATH              the user has this disk now, an image or a folder, and puts
//                          it into its drive, as if it was dropped on the window
//   next-disk              the next one of those that were given
//   eject A                nothing is in this drive any more
//   quit                   ends neo3x, as if the PC was switched off
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "drivers/input.h"
#include "drivers/screen.h"
#include "host/disks.h"

namespace neo3x
{

struct ScriptLine
{
    enum Kind
    {
        Input, // events; none for an empty line
        Idle,
        Picture, // file
        PutDisk, // file
        NextDisk,
        Eject,   // file: the letter
        Quit,
    } kind = Input;
    std::vector<InputEvent> events;
    std::string file;
};

// False with the reason if the line says nothing known
bool ParseLine(const std::string &text, ScriptLine &line, std::string &error);

// Does what the file says ("-": standard input) in a thread of its own, line by
// line as they come, so that a program at the other end of a pipe can wait in
// between. False if there is no such file. `quit` ends neo3x.
bool StartInputScript(const std::string &path, const std::shared_ptr<InputQueue> &input, const std::shared_ptr<Screen> &screen,
                      const std::shared_ptr<Disks> &disks, const std::function<void()> &quit);

} // namespace neo3x
