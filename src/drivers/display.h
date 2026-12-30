// SPDX-License-Identifier: GPL-2.0-or-later
// DISPLAY: the display driver that the original GDI and USER draw with. It is
// a device with 24 bits a pixel, without a palette. docs/DRIVERS.md has what
// they expect of each function.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>
#include "drivers/screen.h"
#include "drivers/surface.h"
#include "kernel/exports.h"

namespace neo3x
{

class Display
{
  public:
    const std::shared_ptr<Screen> screen = std::make_shared<Screen>();

    // What was under a menu: USER saves it, and puts it back.
    bool Save(const Area &area);
    bool Restore(const Area &area) const;
    void Forget() { saved.clear(); }

    // How many copies of the pointer follow it; negative while they are off
    int trail = -7;

  private:
    Area saved_area;
    std::vector<uint8_t> saved;
};

// Of the functions for GDI, by the file they are in
void AddDrawingFunctions(Exports &table); // drawing.cpp
void AddTextFunctions(Exports &table);    // text.cpp
void AddBitmapFunctions(Exports &table);  // dib.cpp

} // namespace neo3x
