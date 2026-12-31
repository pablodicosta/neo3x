// SPDX-License-Identifier: GPL-2.0-or-later
// What GDI has the display driver draw on: the screen, or a bitmap in the
// guest's memory; and the colours and brushes it draws with.
//
// Rows of pixels are worked on in one form for each kind of surface: on the
// screen and on colour bitmaps three bytes a pixel (blue, green, red) or, if the
// screen has a palette, one byte, the number of its colour; on monochrome ones
// one byte (0 or FFh).
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>
#include "drivers/raster.h"
#include "drivers/screen.h"

namespace neo3x
{

class Kernel;

struct Area
{
    int left = 0, top = 0, right = 0, bottom = 0; // without the last two

    int Width() const { return right - left; }
    int Height() const { return bottom - top; }
    bool Empty() const { return left >= right || top >= bottom; }
    Area And(const Area &other) const;
    Area Moved(int across, int down) const { return {left + across, top + down, right + across, bottom + down}; }
};
// A RECT; `otherwise` for a null pointer
Area LoadArea(const Kernel &kernel, uint32_t pointer, const Area &otherwise);

// A colour as GDI keeps it for the driver ("physical"): 0x00RRGGBB or, if the
// screen has a palette, its number, which for White and Black are the last and
// the first; and whether it is white on a monochrome bitmap. A number that comes
// from a program's palette (OfProgram) means another one on the screen.
using Color = uint32_t;
constexpr Color WhiteOnMono = 0x01000000, OfProgram = 0x02000000, White = 0x01ffffff, Black = 0;
Color ColorOfRgb(const Screen &screen, uint32_t rgb); // a COLORREF, 0x00BBGGRR, or 0xFF0000nn for a number
uint32_t RgbOfColor(const Screen &screen, Color color);
constexpr uint32_t SwapRedAndBlue(uint32_t color) { return (color & 0xff) << 16 | (color & 0xff00) | (color >> 16 & 0xff); }

// DRAWMODE: how to mix, and how to widen text
struct DrawMode
{
    unsigned mix = 13;  // 1 to 16; 13 copies
    bool opaque = true; // the background is drawn too
    Color background = White, text = Black;
    int extra = 0; // for all breaks of a line together; 0: none is widened
    int break_extra = 0, break_error = 0, break_rest = 0, breaks = 0;
    int letter_extra = 0;

    static constexpr unsigned BreakErrorPlace = 16; // in DRAWMODE
};
DrawMode LoadDrawMode(const Kernel &kernel, uint32_t pointer);

// A brush, as it lies in GDI's memory (RealizeObject)
struct Brush
{
    enum Kind : uint16_t
    {
        Solid,        // `color`; on a monochrome bitmap `lines`
        Hollow,       // draws nothing
        Hatched,      // `color` where `lines` has a 1, else `background`
        TwoColors,    // the colour of the text where `lines` has a 0, that of the background where it has a 1
        ManyColors,   // `pixels`; on a monochrome bitmap `lines`
        Mixed,        // the same, with numbers of colours that never change
    } kind = Solid;
    uint16_t unused = 0;
    Color color = Black, background = White;
    std::array<uint8_t, 8> lines = {}; // of 8 pixels, a bit for each
    std::array<uint8_t, 8 * 8 * Screen::ColorBytes> pixels = {};
};
Brush BrushOf(Color color); // solid, for what is not dithered
constexpr size_t PlainBrushSize = offsetof(Brush, pixels); // of all kinds but ManyColors and Mixed

// And a pen
struct Pen
{
    uint16_t style = 0;
    uint16_t unused = 0;
    Color color = Black;
};

class Surface
{
  public:
    // The block that GDI gives to every function: our own PDEVICE, or a PBITMAP.
    // If it is neither, the surface has no size.
    Surface(Kernel &kernel, uint32_t device);

    static constexpr unsigned DeviceSize = 4; // PDEVICE
    static void MakeDevice(uint8_t *device);

    int Width() const { return width; }
    Area All() const { return {0, 0, width, height}; }
    bool Mono() const { return mono; }
    bool SameAs(const Surface &other) const { return drawing ? other.drawing != nullptr : !other.drawing && bits == other.bits; }
    size_t PixelBytes() const { return mono ? 1 : pixel_bytes; }
    // Whether its pixels are numbers of colours; those of the screen are its own,
    // those of a bitmap the numbers in a program's palette.
    bool HasNumbers() const { return !mono && OfPaletteScreen(); }
    bool OfPaletteScreen() const { return pixel_bytes == 1; }
    bool IsScreen() const { return drawing != nullptr; }

    // Pixels outside the surface are read as 0. Written ones have to be inside.
    void Read(int x, int y, int count, uint8_t *pixels) const;
    void Write(int x, int y, int count, const uint8_t *pixels);

    // Numbers of colours in a row from a bitmap become the screen's, and back.
    void TakeNumbers(uint8_t *row, int count) const;
    void GiveNumbers(uint8_t *row, int count) const;

    // In the form of this surface's pixels
    void Fill(uint8_t *pixels, int count, Color color) const;
    Color ColorOf(const uint8_t *pixel) const;
    uint32_t RgbOfNumber(Color number) const; // 0x00RRGGBB
    // Whether a pattern of this pixel is white on a monochrome bitmap
    bool IsLight(const uint8_t *pixel) const;

  private:
    uint8_t *Bytes(int y, unsigned first, unsigned count) const;

    const Kernel &kernel;
    int width = 0, height = 0;
    bool mono = false;
    unsigned pixel_bytes; // of a colour surface
    Screen *screen = nullptr;
    std::unique_ptr<Screen::Drawing> drawing;
    // Of a bitmap: a line does not cross from one segment to the next.
    uint32_t bits = 0; // far pointer
    unsigned line_bytes = 0, segment_lines = 0;
};

// Draws rows of a surface through a raster operation.
class Painter
{
  public:
    // `hatch_only`: what is between the lines of a hatch stays.
    Painter(Surface &surface, Rop rop, const Brush *brush, const DrawMode &mode, bool hatch_only = false)
        : to(surface), operation(rop), pattern(UsesPattern(rop) ? brush : nullptr), draw_mode(mode),
          with_gaps(hatch_only && pattern && pattern->kind == Brush::Hatched)
    {
    }
    // The pixels have to be inside. `source`: in the form of the surface, if the
    // operation uses it
    void Row(int x, int y, int count, const uint8_t *source);
    void Paint(const Area &area); // without a source, as much as is inside

  private:
    void MakePattern(int x, int y, int count);

    Surface &to;
    Rop operation;
    const Brush *pattern;
    const DrawMode &draw_mode;
    bool with_gaps;
    std::vector<uint8_t> brushed, before, result, mask;
};

} // namespace neo3x
