// SPDX-License-Identifier: GPL-2.0-or-later
// The last calls of KERNEL and the drivers, for messages about what went wrong
// after them.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include "cpu/guest.h"

namespace neo3x
{

struct Export;

class CallLog
{
  public:
    static constexpr size_t Kept = 16;

    struct Record
    {
        const std::string *module = nullptr;
        const Export *function = nullptr;
        uint16_t cs = 0, ip = 0; // where it returns to
        std::array<uint16_t, Call::MostArgumentBytes / 2> arguments = {};
        bool returned = false;
        uint16_t ax = 0, dx = 0;
    };

    // The number of the call, for its end
    size_t Begin(const std::string &module, const Export &function, const Call &call);
    // The registers hold its result. If it called others meanwhile, its record
    // may be gone.
    void End(size_t number, const Guest &guest);
    const Record &Of(size_t number) const { return records[number % Kept]; }
    // From the oldest to the last one
    void ForEach(const std::function<void(const Record &)> &use) const;

  private:
    std::array<Record, Kept> records = {};
    size_t count = 0;
};

} // namespace neo3x
