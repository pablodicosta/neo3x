// SPDX-License-Identifier: GPL-2.0-or-later
// How a display driver computes pixels: raster operations, the colours of
// monochrome bitmaps, and the places of a line's pixels. Nothing here knows of
// the guest. docs/DRIVERS.md says where the rules come from.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace neo3x
{

// A raster operation: the result for each combination of a bit of the pattern
// (4), the source (2) and the destination (1).
using Rop = uint8_t;
constexpr Rop CopyPattern = 0xf0, CopySource = 0xcc;

constexpr bool UsesPattern(Rop rop) { return (rop >> 4) != (rop & 15); }
constexpr bool UsesSource(Rop rop) { return (rop >> 2 & 0x33) != (rop & 0x33); }
constexpr bool UsesDestination(Rop rop) { return (rop >> 1 & 0x55) != (rop & 0x55); }

// GDI's modes for pens and brushes (1 to 16): only of pattern and destination
Rop RopOfMode(unsigned mode);

// destination = operation of the three. Those that the operation does not use
// may be null.
void Combine(Rop rop, const uint8_t *pattern, const uint8_t *source, uint8_t *destination, size_t count);

// Colours are 0x00RRGGBB here, the order in which the pixels are stored.
// The 16 of a VGA, in the order of its bitmaps' tables, and the nearest of
// them, as the original driver chooses it
extern const std::array<uint32_t, 16> VgaColors;
unsigned NearestVgaColor(uint32_t color);
// The 256 colours that a program gets when it asks for a bitmap with a table of
// so many: these 16, all of 6 strengths each of red, green and blue, and greys
uint32_t TableColor(unsigned number);
unsigned NearestTableColor(uint32_t color);
// Whether one is white rather than black on a monochrome bitmap
bool IsNearWhite(uint32_t color);
// A brush of it there: 8 lines of 8 pixels
std::array<uint8_t, 8> Dither(uint32_t color);

// The pixels of a line that is in pieces: for each piece Start, then one Next
// for each pixel. The last point of a piece is not one of them.
class LineWalk
{
  public:
    // How the line is broken up: a bit for each part, from the highest on
    static constexpr uint8_t Solid = 0xff, Dashed = 0xe7, Dotted = 0xaa, DashDotted = 0xe4, DashDotDotted = 0xea;
    explicit LineWalk(uint8_t broken_up) : style(broken_up) {}

    void Start(int from_x, int from_y, int to_x, int to_y);
    bool Next(); // false after the last pixel
    int x = 0, y = 0;
    bool drawn = false; // or between two parts

  private:
    // Where the walk is in the style, in 256ths of a part: a part is 4 pixels
    // long along x, and nearly 3 along y.
    static constexpr unsigned PartUnits = 256, UnitsAlongX = 64, UnitsAlongY = 85;
    uint8_t style;
    unsigned progress = 0;

    bool along_x = false;
    int long_step = 0, short_step = 0;     // 1 or -1
    int long_length = 0, short_length = 0;
    int left = 0, rest = 0, base = 0;      // pixels to come; how far the short way is behind
    bool half_goes_on = false;
};

} // namespace neo3x
