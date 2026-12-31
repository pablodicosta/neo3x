// SPDX-License-Identifier: GPL-2.0-or-later
// DISPLAY's functions for a palette of 256 colours. GDI decides which colours
// programs get and at which numbers; the driver only keeps them, and the table
// from the numbers in the drawing program's palette to those on the screen.
#include <cstddef>
#include <cstdint>
#include "cpu/bytes.h"
#include "drivers/display.h"
#include "drivers/drivers.h"
#include "drivers/screen.h"
#include "drivers/surface.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"

namespace neo3x
{

Display::Numbers Display::SameNumbers()
{
    Numbers same;
    for (unsigned number = 0; number < same.size(); ++number)
        same[number] = uint8_t(number);
    return same;
}

void Display::SetNumbers(const Numbers &on_screen)
{
    numbers = on_screen;
    // Of several that are the same on the screen, the first counts.
    numbers_back = SameNumbers();
    for (size_t number = numbers.size(); number--;)
        numbers_back[numbers[number]] = uint8_t(number);
}

namespace
{

using W = uint16_t; // a word
using L = uint32_t; // a far pointer

constexpr unsigned EntryBytes = 4; // red, green, blue, 0

void SetPalette(Kernel &kernel, W first, W count, L colors)
{
    Screen &screen = *kernel.drivers->display.screen;
    const Screen::Drawing drawing(screen);
    for (unsigned i = 0; i < count && first + i < Screen::PaletteSize; ++i)
        if (const uint8_t *const at = kernel.guest.At(colors + i * EntryBytes, EntryBytes))
            screen.SetPaletteColor(first + i, SwapRedAndBlue(Load32(at)));
}

void GetPalette(Kernel &kernel, W first, W count, L colors)
{
    const Screen &screen = *kernel.drivers->display.screen;
    for (unsigned i = 0; i < count && first + i < Screen::PaletteSize; ++i)
        if (uint8_t *const at = kernel.guest.At(colors + i * EntryBytes, EntryBytes))
            Store32(at, SwapRedAndBlue(screen.PaletteColor(first + i)));
}

// A word for each number; null for a table that changes nothing
void SetPaletteTranslation(Kernel &kernel, L table)
{
    Display::Numbers numbers = Display::SameNumbers();
    if (const uint8_t *const at = table ? kernel.guest.At(table, 2 * Screen::PaletteSize) : nullptr)
        for (size_t i = 0; i < numbers.size(); ++i)
            numbers[i] = at[2 * i];
    kernel.drivers->display.SetNumbers(numbers);
}

void GetPaletteTranslation(Kernel &kernel, L table)
{
    const Display::Numbers &numbers = kernel.drivers->display.numbers;
    if (uint8_t *const at = kernel.guest.At(table, 2 * Screen::PaletteSize))
        for (size_t i = 0; i < numbers.size(); ++i)
            Store16(at + 2 * i, numbers[i]);
}

// Gives the pixels of an area other numbers.
void UpdateColors(Kernel &kernel, W x, W y, W width, W height, L table)
{
    Screen &screen = *kernel.drivers->display.screen;
    const uint8_t *const at = kernel.guest.At(table, 2 * Screen::PaletteSize);
    if (!at || !screen.HasPalette())
        return;
    const Screen::Drawing drawing(screen);
    const Area area = Area{x, y, x + width, y + height}.And({0, 0, screen.Width(), screen.Height()});
    for (int row = area.top; row < area.bottom; ++row)
        for (int column = area.left; column < area.right; ++column)
        {
            uint8_t &pixel = screen.Row(row)[column];
            pixel = at[2 * pixel];
        }
}

} // namespace

void AddPaletteFunctions(Exports &table)
{
    table.Add(22, "SETPALETTE", SetPalette);
    table.Add(23, "GETPALETTE", GetPalette);
    table.Add(24, "SETPALTRANS", SetPaletteTranslation);
    table.Add(25, "GETPALTRANS", GetPaletteTranslation);
    table.Add(26, "UPDATECOLORS", UpdateColors);
}

} // namespace neo3x
