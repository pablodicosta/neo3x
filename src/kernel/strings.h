// SPDX-License-Identifier: GPL-2.0-or-later
// Text in Windows' character set (ANSI): what counts as the same letter.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace neo3x
{

// a-z and E0h-FEh without F7h (the division sign) have a capital letter 20h
// below.
constexpr uint8_t UpperLetter(uint8_t c)
{
    return (c >= 'a' && c <= 'z') || (c >= 0xe0 && c <= 0xfe && c != 0xf7) ? uint8_t(c - 0x20) : c;
}
constexpr uint8_t LowerLetter(uint8_t c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0xde && c != 0xd7) ? uint8_t(c + 0x20) : c;
}

std::string UpperText(std::string_view text);
bool SameText(std::string_view a, std::string_view b);

} // namespace neo3x
