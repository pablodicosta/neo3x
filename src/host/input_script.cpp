// SPDX-License-Identifier: GPL-2.0-or-later
#include "host/input_script.h"
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <functional>
#include <ios>
#include <istream>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "drivers/input.h"
#include "drivers/screen.h"
#include "host/disks.h"

namespace neo3x
{

namespace
{

constexpr auto RestTime = std::chrono::milliseconds(150); // longer than between two ticks; Solitaire has a timer of 250

bool ParseNumbers(std::istringstream &words, int base, std::vector<long> &values, std::string &error)
{
    for (std::string word; words >> word;)
    {
        size_t used = 0;
        try
        {
            values.push_back(std::stol(word, &used, base));
        }
        catch (const std::exception &) // no number, or too long
        {
        }
        if (used != word.size())
        {
            error = "\"" + word + "\" is not a " + (base == 16 ? "hexadecimal " : "") + "number";
            return false;
        }
    }
    return true;
}

bool ParseKeys(const std::vector<long> &values, std::vector<InputEvent> &events, std::string &error)
{
    for (const long value : values)
    {
        const long prefix = value >> 8;
        if (value < 0 || (prefix != 0 && prefix != 0xe0))
        {
            error = "a scan code is 01 to FF, or E001 to E0FF";
            return false;
        }
        InputEvent event;
        event.code = uint16_t((prefix ? InputEvent::Extended : 0) | (value & 0xff));
        events.push_back(event);
    }
    return true;
}

bool ParsePlace(const std::vector<long> &values, InputEvent &event, std::string &error)
{
    for (const long value : values)
        if (value < std::numeric_limits<int16_t>::min() || value > std::numeric_limits<int16_t>::max())
        {
            error = "the mouse cannot move that far at once";
            return false;
        }
    event.x = int16_t(values[0]);
    event.y = int16_t(values[1]);
    return true;
}

bool WritePicture(const std::string &path, Screen &screen)
{
    std::vector<uint8_t> picture;
    uint64_t number = 0;
    screen.TakePicture(picture, number);
    for (size_t i = 0; i < picture.size(); i += Screen::ColorBytes)
        std::swap(picture[i], picture[i + 2]); // to red, green, blue
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << screen.Width() << ' ' << screen.Height() << "\n255\n";
    file.write(reinterpret_cast<const char *>(picture.data()), std::streamsize(picture.size()));
    return bool(file.flush());
}

} // namespace

bool ParseLine(const std::string &text, ScriptLine &line, std::string &error)
{
    std::istringstream words(text);
    std::string command;
    if (!(words >> command))
        return true;
    static constexpr struct
    {
        const char *command;
        ScriptLine::Kind kind;
        const char *missing;
    } with_text[] = {{"picture", ScriptLine::Picture, "the name of the file to write"},
                     {"disk", ScriptLine::PutDisk, "an image or a folder"},
                     {"eject", ScriptLine::Eject, "the letter of the drive"}};
    for (const auto &one : with_text)
        if (command == one.command)
        {
            line.kind = one.kind;
            std::getline(words >> std::ws, line.file);
            if (line.file.empty())
                error = "after \"" + command + "\" comes " + one.missing;
            return !line.file.empty();
        }
    std::vector<long> values;
    if (!ParseNumbers(words, command == "keys" ? 16 : 10, values, error))
        return false;
    if (command == "keys")
        return ParseKeys(values, line.events, error);
    InputEvent event;
    if ((command == "mouse" || command == "pointer") && values.size() == 2)
    {
        event.kind = command == "mouse" ? InputEvent::Move : InputEvent::Place;
        line.events = {event};
        return ParsePlace(values, line.events.front(), error);
    }
    if (command == "buttons" && values.size() == 1 && values[0] >= 0 && values[0] <= 3)
    {
        event.kind = InputEvent::Buttons;
        event.code = uint16_t(values[0]);
        line.events = {event};
        return true;
    }
    // Where it is, from the middle to the right and down, and the buttons as a sum of 1, 2, 4 and 8
    if (command == "joystick" && values.size() == 3 && std::abs(values[0]) <= 0x7fff && std::abs(values[1]) <= 0x7fff && values[2] >= 0 && values[2] < 16)
    {
        event.kind = InputEvent::Stick;
        event.x = int16_t(values[0]);
        event.y = int16_t(values[1]);
        event.code = uint16_t(InputEvent::Connected | values[2]);
        line.events = {event};
        return true;
    }
    const bool is_single = command == "idle" || command == "quit" || command == "next-disk";
    if (is_single && values.empty())
    {
        line.kind = command == "idle" ? ScriptLine::Idle : command == "quit" ? ScriptLine::Quit : ScriptLine::NextDisk;
        return true;
    }
    error = command == "mouse"     ? "after \"mouse\" come two numbers: how far to the right and down"
            : command == "pointer" ? "after \"pointer\" come two numbers: the pixel, from the left and from the top"
            : command == "buttons" ? "after \"buttons\" comes one number: 0 none, 1 left, 2 right, 3 both"
            : command == "joystick" ? "after \"joystick\" come three numbers: to the right and down, from -32767 to 32767, and the buttons"
            : is_single
                ? "after \"" + command + "\" comes nothing"
                : "there is no command \"" + command + "\", only keys, mouse, pointer, buttons, joystick, disk, next-disk, eject, idle, picture and quit";
    return false;
}

bool StartInputScript(const std::string &path, const std::shared_ptr<InputQueue> &input, const std::shared_ptr<Screen> &screen,
                      const std::shared_ptr<Disks> &disks, const std::function<void()> &quit)
{
    std::ifstream file(path == "-" ? "/dev/stdin" : path);
    if (!file)
        return false;
    input->SetOpen(true);
    // It may still wait for a line when neo3x ends, so nobody waits for it.
    std::thread([file = std::move(file), path, input, screen, disks, quit]() mutable {
        std::string text;
        for (unsigned number = 1; std::getline(file, text); ++number)
        {
            ScriptLine line;
            std::string error;
            if (!ParseLine(text, line, error))
            {
                std::fprintf(stderr, "neo3x: line %u of the input script %s was left out: %s\n", number, path.c_str(), error.c_str());
                continue;
            }
            for (const InputEvent &event : line.events)
                input->Put(event);
            if (line.kind == ScriptLine::Idle)
                input->AwaitRest(RestTime);
            else if (line.kind == ScriptLine::Picture && !WritePicture(line.file, *screen))
                std::fprintf(stderr, "neo3x: line %u of the input script %s: cannot write the picture %s: %s\n", number, path.c_str(),
                             line.file.c_str(), std::strerror(errno));
            else if (line.kind == ScriptLine::PutDisk && !disks->Replace({line.file}, error))
                std::fprintf(stderr, "neo3x: line %u of the input script %s: %s\n", number, path.c_str(), error.c_str());
            else if (line.kind == ScriptLine::NextDisk)
                disks->PutInNext();
            else if (line.kind == ScriptLine::Eject && !disks->Eject(line.file[0]))
                std::fprintf(stderr, "neo3x: line %u of the input script %s: %s is no drive with a disk that can be taken out\n", number, path.c_str(),
                             line.file.c_str());
            else if (line.kind == ScriptLine::Quit)
                quit();
        }
        input->SetOpen(false);
    }).detach();
    return true;
}

} // namespace neo3x
