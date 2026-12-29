// SPDX-License-Identifier: GPL-2.0-or-later
// Makes the NE file of a built-in module, so that the loader treats it like
// one that comes from a disk.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "kernel/exports.h"

namespace neo3x
{

struct BuiltInModule
{
    struct Name
    {
        unsigned ordinal;
        std::string name;
        uint8_t segment; // CodeSegment, DataSegment or Module::ConstantSegment
        uint16_t offset;
    };
    static constexpr uint8_t CodeSegment = 1, DataSegment = 2;

    std::string name;
    std::vector<Name> exports;
    std::map<std::string, uint16_t> internal; // code that is not exported
    std::vector<uint8_t> code, data;
    std::vector<uint8_t> resources; // an NE file whose resources it gets, or nothing

    std::vector<uint8_t> File() const;
};

} // namespace neo3x
