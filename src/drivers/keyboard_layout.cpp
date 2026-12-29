// SPDX-License-Identifier: GPL-2.0-or-later
#include "drivers/keyboard_layout.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>

namespace neo3x::layout
{

namespace
{

// The virtual key of each scan code
constexpr uint8_t Keys[] = {
    0xff, 0x1b, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x30, 0xbd, 0xbb, 0x08, 0x09,
    0x51, 0x57, 0x45, 0x52, 0x54, 0x59, 0x55, 0x49, 0x4f, 0x50, 0xdb, 0xdd, 0x0d, 0x11, 0x41, 0x53,
    0x44, 0x46, 0x47, 0x48, 0x4a, 0x4b, 0x4c, 0xba, 0xde, 0xc0, 0x10, 0xdc, 0x5a, 0x58, 0x43, 0x56,
    0x42, 0x4e, 0x4d, 0xbc, 0xbe, 0xbf, 0x10, 0x6a, 0x12, 0x20, 0x14, 0x70, 0x71, 0x72, 0x73, 0x74,
    0x75, 0x76, 0x77, 0x78, 0x79, 0x90, 0x91, 0x24, 0x26, 0x21, 0x6d, 0x25, 0x0c, 0x27, 0x6b, 0x23,
    0x28, 0x22, 0x2d, 0x2e, 0xff, 0xff, 0xe2, 0x7a, 0x7b,
};
// Those of the number pad with Num Lock on, from FirstOfPad
constexpr uint8_t Numbers[] = {0x67, 0x68, 0x69, 0, 0x64, 0x65, 0x66, 0, 0x61, 0x62, 0x63, 0x60, Decimal};

struct Characters
{
    uint8_t key;
    char plain, shifted;
};
// Without the letters and the digits of the number pad. Of two keys for a
// character the first counts.
constexpr Characters Others[] = {
    {'0', '0', ')'},   {'1', '1', '!'},   {'2', '2', '@'},   {'3', '3', '#'},   {'4', '4', '$'},    {'5', '5', '%'},
    {'6', '6', '^'},   {'7', '7', '&'},   {'8', '8', '*'},   {'9', '9', '('},   {0xba, ';', ':'},   {0xbb, '=', '+'},
    {0xbc, ',', '<'},  {0xbd, '-', '_'},  {0xbe, '.', '>'},  {0xbf, '/', '?'},  {0xc0, '`', '~'},   {0xdb, '[', '{'},
    {0xdc, '\\', '|'}, {0xdd, ']', '}'},  {0xde, '\'', '"'}, {0xe2, '\\', '|'}, {0x6a, '*', '*'},   {0x6b, '+', '+'},
    {0x6d, '-', '-'},  {0x6e, '.', '.'},  {0x6f, '/', '/'},  {Back, 8, 8},      {Tab, 9, 9},        {Return, 13, 13},
    {Escape, 27, 27},  {Space, ' ', ' '}, {Cancel, 3, 3}};

struct ControlCharacter
{
    uint8_t key;
    bool shift;
    uint8_t character;
};
constexpr ControlCharacter WithControlKey[] = {{Cancel, false, 3},  {Back, false, 0x7f}, {Return, false, 10}, {Escape, false, 27},
                                               {Space, false, ' '}, {0xdb, false, 0x1b}, {0xdc, false, 0x1c}, {0xdd, false, 0x1d},
                                               {0xe2, false, 0x1c}, {'2', true, 0},      {'6', true, 0x1e},   {0xbd, true, 0x1f}};

struct Name
{
    uint8_t scan_code;
    std::string_view name;
};
// Keys that are not called after their character
constexpr Name Names[] = {
    {0x01, "Esc"},       {0x0e, "Backspace"}, {0x0f, "Tab"},   {0x1c, "Enter"},     {0x1d, "Ctrl"},  {0x2a, "Shift"},
    {0x36, "Right Shift"}, {0x37, "Num *"},   {0x38, "Alt"},   {0x39, "Space"},     {0x3a, "Caps Lock"}, {0x45, "Pause"},
    {0x46, "Scroll Lock"}, {0x47, "Num 7"},   {0x48, "Num 8"}, {0x49, "Num 9"},     {0x4a, "Num -"}, {0x4b, "Num 4"},
    {0x4c, "Num 5"},     {0x4d, "Num 6"},     {0x4e, "Num +"}, {0x4f, "Num 1"},     {0x50, "Num 2"}, {0x51, "Num 3"},
    {0x52, "Num 0"},     {0x53, "Num Del"},   {0x54, "<00>"},   {0x57, "F11"},   {0x58, "F12"},       {0x60, "F11"},   {0x61, "F12"},
    {0x62, "F13"},       {0x63, "F14"},       {0x64, "F15"},   {0x65, "F16"},       {0x66, "F17"},   {0x67, "F18"}};
constexpr Name ExtendedNames[] = {
    {0x01, "Prnt Scrn"}, {0x1c, "Num Enter"}, {0x1d, "Right Ctrl"}, {0x35, "Num /"}, {0x38, "Right Alt"}, {0x45, "Num Lock"},
    {0x46, "Break"},     {0x47, "Home"},      {0x48, "Up"},         {0x49, "Page Up"}, {0x4b, "Left"},    {0x4d, "Right"},
    {0x4f, "End"},       {0x50, "Down"},      {0x51, "Page Down"},  {0x52, "Insert"}, {0x53, "Delete"},   {0x54, "<00>"},   {0x5c, "Clear"}};
constexpr unsigned FirstFunctionKey = 0x3b, LastFunctionKey = 0x44;

// Characters from 80h on, the nearest one where there is none
constexpr uint8_t ToOem[] = {
    0x80, 0x81, 0x2c, 0x9f, 0x2c, 0x5f, 0xfd, 0xfc, 0x88, 0x25, 0x53, 0x3c, 0x4f, 0x8d, 0x8e, 0x8f,
    0x90, 0x60, 0x27, 0x22, 0x22, 0xf9, 0x2d, 0x5f, 0x98, 0x99, 0x73, 0x3e, 0x6f, 0x9d, 0x9e, 0x59,
    0x20, 0xad, 0x9b, 0x9c, 0x0f, 0x9d, 0xdd, 0x15, 0x22, 0x63, 0xa6, 0xae, 0xaa, 0x2d, 0x72, 0x5f,
    0xf8, 0xf1, 0xfd, 0x33, 0x27, 0xe6, 0x14, 0xfa, 0x2c, 0x31, 0xa7, 0xaf, 0xac, 0xab, 0x5f, 0xa8,
    0x41, 0x41, 0x41, 0x41, 0x8e, 0x8f, 0x92, 0x80, 0x45, 0x90, 0x45, 0x45, 0x49, 0x49, 0x49, 0x49,
    0x44, 0xa5, 0x4f, 0x4f, 0x4f, 0x4f, 0x99, 0x78, 0x4f, 0x55, 0x55, 0x55, 0x9a, 0x59, 0x5f, 0xe1,
    0x85, 0xa0, 0x83, 0x61, 0x84, 0x86, 0x91, 0x87, 0x8a, 0x82, 0x88, 0x89, 0x8d, 0xa1, 0x8c, 0x8b,
    0x64, 0xa4, 0x95, 0xa2, 0x93, 0x6f, 0x94, 0xf6, 0x6f, 0x97, 0xa3, 0x96, 0x81, 0x79, 0x5f, 0x98,
};
constexpr uint8_t ToAnsi[] = {
    0xc7, 0xfc, 0xe9, 0xe2, 0xe4, 0xe0, 0xe5, 0xe7, 0xea, 0xeb, 0xe8, 0xef, 0xee, 0xec, 0xc4, 0xc5,
    0xc9, 0xe6, 0xc6, 0xf4, 0xf6, 0xf2, 0xfb, 0xf9, 0xff, 0xd6, 0xdc, 0xa2, 0xa3, 0xa5, 0x50, 0x83,
    0xe1, 0xed, 0xf3, 0xfa, 0xf1, 0xd1, 0xaa, 0xba, 0xbf, 0x5f, 0xac, 0xbd, 0xbc, 0xa1, 0xab, 0xbb,
    0x5f, 0x5f, 0x5f, 0xa6, 0xa6, 0xa6, 0xa6, 0x2b, 0x2b, 0xa6, 0xa6, 0x2b, 0x2b, 0x2b, 0x2b, 0x2b,
    0x2b, 0x2d, 0x2d, 0x2b, 0x2d, 0x2b, 0xa6, 0xa6, 0x2b, 0x2b, 0x2d, 0x2d, 0xa6, 0x2d, 0x2b, 0x2d,
    0x2d, 0x2d, 0x2d, 0x2b, 0x2b, 0x2b, 0x2b, 0x2b, 0x2b, 0x2b, 0x2b, 0x5f, 0x5f, 0xa6, 0x5f, 0x5f,
    0x5f, 0xdf, 0x5f, 0xb6, 0x5f, 0x5f, 0xb5, 0x5f, 0x5f, 0x5f, 0x5f, 0x5f, 0x5f, 0x5f, 0x5f, 0x5f,
    0x5f, 0xb1, 0x5f, 0x5f, 0x5f, 0x5f, 0xf7, 0x5f, 0xb0, 0x95, 0xb7, 0x5f, 0x6e, 0xb2, 0x5f, 0x5f,
};

bool IsLetter(unsigned key) { return key >= 'A' && key <= 'Z'; }

const Characters *Find(unsigned key)
{
    const auto found = std::find_if(std::begin(Others), std::end(Others), [&](const Characters &one) { return one.key == key; });
    return found == std::end(Others) ? nullptr : found;
}

template <size_t count> std::string_view NameIn(const Name (&names)[count], unsigned scan_code)
{
    const auto found = std::find_if(names, names + count, [&](const Name &one) { return one.scan_code == scan_code; });
    return found == names + count ? std::string_view() : found->name;
}

} // namespace

uint8_t KeyOf(unsigned scan_code) { return scan_code < std::size(Keys) ? Keys[scan_code] : uint8_t(0); }

uint8_t NumberOf(unsigned scan_code)
{
    return scan_code >= FirstOfPad && scan_code <= LastOfPad ? Numbers[scan_code - FirstOfPad] : uint8_t(0);
}

uint8_t ScanCodeOf(unsigned key)
{
    if (!key || key == Unknown)
        return 0;
    for (unsigned code = 1; code < std::size(Keys); ++code)
        if (Keys[code] == key || NumberOf(code) == key)
            return uint8_t(code);
    return 0;
}

uint8_t CharacterOf(unsigned key)
{
    const Characters *found = Find(key);
    return found ? uint8_t(found->plain) : IsLetter(key) ? uint8_t(key) : uint8_t(0);
}

int CharacterOf(unsigned key, const State &state)
{
    if (state.control)
    {
        if (state.menu)
            return -1;
        if (IsLetter(key))
            return int(key - '@');
        const auto found = std::find_if(std::begin(WithControlKey), std::end(WithControlKey), [&](const ControlCharacter &one) {
            return one.key == key && one.shift == state.shift;
        });
        return found == std::end(WithControlKey) ? -1 : found->character;
    }
    if (IsLetter(key))
        return int(state.shift != state.capital ? key : key + ('a' - 'A'));
    if (key >= NumberPad0 && key <= NumberPad0 + 9)
        return state.menu ? -1 : int(key - NumberPad0 + '0'); // with Alt they are the number of a character
    const Characters *found = Find(key);
    return !found ? -1 : state.shift ? found->shifted : found->plain;
}

int KeyFor(uint8_t character)
{
    // Three that the driver has as Ctrl with 2, 6 and -, and characters that
    // more than one key gives
    switch (character)
    {
    case 0x80:
        return '2' | WithControl;
    case 0x9e:
        return '6' | WithControl;
    case 0x9f:
        return 0xbd | WithControl;
    default:
        break;
    }
    if (IsLetter(character))
        return character | WithShift;
    if (IsLetter(unsigned(character - ('a' - 'A'))))
        return character - ('a' - 'A');
    if (!character || character >= 0x80)
        return -1;
    for (const Characters &one : Others)
        if (uint8_t(one.plain) == character)
            return one.key;
        else if (uint8_t(one.shifted) == character)
            return one.key | WithShift;
    for (const ControlCharacter &one : WithControlKey)
        if (one.character == character)
            return one.shift ? -1 : one.key | WithControl;
    return character < ' ' && IsLetter(character + '@') ? (character + '@') | WithControl : -1;
}

int KeyForOem(uint8_t character)
{
    return character == Cancel ? 'C' | WithControl : character < 0x80 ? KeyFor(character) : -1;
}

std::string NameOf(unsigned code)
{
    const unsigned scan_code = code & 0xff;
    const bool same_side = code & 0x200;
    std::string_view name;
    if (code & 0x100)
    {
        if (same_side)
            for (const unsigned both : {0x1cu, 0x1du, 0x38u})
                if (scan_code == both)
                    return NameOf(both);
        name = NameIn(ExtendedNames, scan_code);
    }
    else
    {
        if (same_side && scan_code == 0x36)
            return NameOf(0x2a);
        if (scan_code >= FirstFunctionKey && scan_code <= LastFunctionKey)
            return "F" + std::to_string(scan_code - FirstFunctionKey + 1);
        name = NameIn(Names, scan_code);
    }
    if (!name.empty())
        return std::string(name);
    const uint8_t character = scan_code < FirstOfPad || scan_code > LastOfPad ? CharacterOf(KeyOf(scan_code)) : uint8_t(0);
    return character > ' ' && KeyOf(scan_code) != 0x6a ? std::string(1, char(character)) : "";
}

uint8_t OemOf(uint8_t ansi) { return ansi < 0x80 ? ansi : ToOem[ansi - 0x80]; }

uint8_t AnsiOf(uint8_t oem)
{
    switch (oem)
    {
    case 0x0f:
        return 0xa4; // the currency sign, as DOS shows this character
    case 0x14:
        return 0xb6; // the paragraph sign
    case 0x15:
        return 0xa7; // the section sign
    default:
        return oem < 0x80 ? oem : ToAnsi[oem - 0x80];
    }
}

} // namespace neo3x::layout
