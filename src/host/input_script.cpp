// SPDX-License-Identifier: GPL-2.0-or-later
#include "host/input_script.h"
#include <cstdint>
#include <cstdio>
#include <exception>
#include <fstream>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "drivers/input.h"

namespace neo3x
{

bool ParseInput(const std::string &line, std::vector<InputEvent> &events, std::string &error)
{
    std::istringstream words(line);
    std::string command, word;
    if (!(words >> command))
        return true; // an empty line
    std::vector<long> values;
    const int base = command == "keys" ? 16 : 10;
    while (words >> word)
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
    InputEvent event;
    if (command == "keys")
    {
        for (const long value : values)
        {
            const long prefix = value >> 8;
            if (value < 0 || (prefix != 0 && prefix != 0xe0))
            {
                error = "a scan code is 01 to FF, or E001 to E0FF";
                return false;
            }
            event.code = uint16_t((prefix ? InputEvent::Extended : 0) | (value & 0xff));
            events.push_back(event);
        }
        return true;
    }
    if (command == "mouse" && values.size() == 2)
    {
        for (const long value : values)
            if (value < std::numeric_limits<int16_t>::min() || value > std::numeric_limits<int16_t>::max())
            {
                error = "the mouse cannot move that far at once";
                return false;
            }
        event.kind = InputEvent::Move;
        event.x = int16_t(values[0]);
        event.y = int16_t(values[1]);
        events.push_back(event);
        return true;
    }
    if (command == "buttons" && values.size() == 1 && values[0] >= 0 && values[0] <= 3)
    {
        event.kind = InputEvent::Buttons;
        event.code = uint16_t(values[0]);
        events.push_back(event);
        return true;
    }
    error = command == "mouse"     ? "after \"mouse\" come two numbers: how far to the right and down"
            : command == "buttons" ? "after \"buttons\" comes one number: 0 none, 1 left, 2 right, 3 both"
                                   : "there is no command \"" + command + "\", only keys, mouse and buttons";
    return false;
}

bool ReadInputScript(const std::string &path, const std::shared_ptr<InputQueue> &input)
{
    std::ifstream file(path == "-" ? "/dev/stdin" : path);
    if (!file)
        return false;
    input->SetOpen(true);
    // It may still wait for a line when neo3x ends, so nobody waits for it.
    std::thread([file = std::move(file), path, input]() mutable {
        std::string line;
        for (unsigned number = 1; std::getline(file, line); ++number)
        {
            std::vector<InputEvent> events;
            std::string error;
            if (!ParseInput(line, events, error))
                std::fprintf(stderr, "neo3x: line %u of the input script %s was left out: %s\n", number, path.c_str(), error.c_str());
            else
                for (const InputEvent &event : events)
                    input->Put(event);
        }
        input->SetOpen(false);
    }).detach();
    return true;
}

} // namespace neo3x
