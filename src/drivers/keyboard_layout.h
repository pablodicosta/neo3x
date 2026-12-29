// SPDX-License-Identifier: GPL-2.0-or-later
// A US keyboard with 102 keys as KEYBOARD.DRV of Windows 3.1 describes it:
// scan codes, virtual keys, characters and names. What each table has was
// measured (tests/kernel/keys.asm).
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace neo3x::layout
{

// Virtual keys that the code names
enum Key : uint8_t
{
    Cancel = 0x03,
    Back = 0x08,
    Tab = 0x09,
    Return = 0x0d,
    Shift = 0x10,
    Control = 0x11,
    Menu = 0x12, // Alt
    Pause = 0x13,
    Capital = 0x14,
    Escape = 0x1b,
    Space = 0x20,
    Snapshot = 0x2c,
    NumberPad0 = 0x60,
    Decimal = 0x6e,
    Divide = 0x6f,
    NumLock = 0x90,
    Scroll = 0x91,
    Unknown = 0xff,
};

constexpr uint16_t FirstOfPad = 0x47, LastOfPad = 0x53; // scan codes of the number pad

uint8_t KeyOf(unsigned scan_code);
uint8_t ScanCodeOf(unsigned key);
// The key on the number pad with Num Lock on, or 0
uint8_t NumberOf(unsigned scan_code);
// Without Shift, letters as capitals; 0 if it has none
uint8_t CharacterOf(unsigned key);

struct State
{
    bool shift = false, control = false, menu = false, capital = false;
};
// The character that a key gives, or -1
int CharacterOf(unsigned key, const State &state);

// The key for a character, with these bits for what has to be held; or -1
constexpr uint16_t WithShift = 0x100, WithControl = 0x200;
int KeyFor(uint8_t character);
int KeyForOem(uint8_t character);

// Bit 8 of the code: an extended key; bit 9: left and right are the same.
std::string NameOf(unsigned code);

// Between Windows' character set and that of DOS (code page 437)
uint8_t OemOf(uint8_t ansi);
uint8_t AnsiOf(uint8_t oem);

} // namespace neo3x::layout
