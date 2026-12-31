// SPDX-License-Identifier: GPL-2.0-or-later
// DISPLAY: the display driver that the original GDI and USER draw with. It is
// a device with 24 bits a pixel, or one with a palette of 256 colours.
// docs/DRIVERS.md has what they expect of each function.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>
#include "drivers/screen.h"
#include "drivers/surface.h"
#include "kernel/exports.h"

namespace neo3x
{

class Display
{
  public:
    explicit Display(std::shared_ptr<Screen> shown) : screen(std::move(shown)) {}
    const std::shared_ptr<Screen> screen;

    // What was under a menu: USER saves it, and puts it back.
    bool Save(const Area &area);
    bool Restore(const Area &area) const;
    void Forget() { saved.clear(); }

    // How many copies of the pointer follow it; negative while they are off
    int trail = -7;

    // With a palette: what the numbers in a program's palette are on the screen
    // (GDI says so whenever another program draws), and back.
    using Numbers = std::array<uint8_t, Screen::PaletteSize>;
    void SetNumbers(const Numbers &on_screen);
    static Numbers SameNumbers();
    Numbers numbers = SameNumbers(), numbers_back = SameNumbers();

  private:
    Area saved_area;
    std::vector<uint8_t> saved;
};

// Of the functions for GDI, by the file they are in
void AddDrawingFunctions(Exports &table); // drawing.cpp
void AddTextFunctions(Exports &table);    // text.cpp
void AddBitmapFunctions(Exports &table);  // dib.cpp
void AddPaletteFunctions(Exports &table); // palette.cpp

} // namespace neo3x
