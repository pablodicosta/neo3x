// SPDX-License-Identifier: GPL-2.0-or-later
#include "drivers/display.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>
#include "cpu/bytes.h"
#include "drivers/drivers.h"
#include "drivers/raster.h"
#include "drivers/screen.h"
#include "drivers/surface.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"
#include "kernel/profile.h"

namespace neo3x
{

bool Display::Save(const Area &area)
{
    saved_area = area.And({0, 0, screen->Width(), screen->Height()});
    saved.clear();
    if (saved_area.Empty())
        return false;
    const Screen::Drawing drawing(*screen);
    const auto size = int(screen->PixelBytes());
    for (int y = saved_area.top; y < saved_area.bottom; ++y)
        saved.insert(saved.end(), screen->Row(y) + saved_area.left * size, screen->Row(y) + saved_area.right * size);
    return true;
}

bool Display::Restore(const Area &area) const
{
    const Area wanted = area.And({0, 0, screen->Width(), screen->Height()});
    if (saved.empty() || wanted.left != saved_area.left || wanted.top != saved_area.top || wanted.right != saved_area.right ||
        wanted.bottom != saved_area.bottom)
        return false;
    const Screen::Drawing drawing(*screen);
    const size_t row = size_t(saved_area.Width()) * screen->PixelBytes();
    for (int y = 0; y < saved_area.Height(); ++y)
        std::copy_n(&saved[size_t(y) * row], row, screen->Row(saved_area.top + y) + saved_area.left * int(screen->PixelBytes()));
    return true;
}

namespace
{

using W = uint16_t; // a word
using L = uint32_t; // a long or a far pointer

// Kinds of objects (RealizeObject, EnumObj)
constexpr W PenObject = 1, BrushObject = 2;
// LOGBRUSH
constexpr W SolidStyle = 0, HollowStyle = 1, HatchedStyle = 2, PatternStyle = 3;

// GDIINFO, word by word. The numbers are those of a VGA; its size and colours
// are written over them.
enum InformationWord : unsigned
{
    WidthInMillimetres = 2,
    HeightInMillimetres,
    WidthInPixels,
    HeightInPixels,
    PixelBits,
    PlaneCount,
    PenCount = 9,
    ColorCount = 12,
    DeviceSize,
    RasterAbilities = 19,
    PaletteColorCount = 52,
    FixedColorCount,
    PaletteBits
};
constexpr int16_t Information[] = {
    0x30a, 1,                               // Windows 3.1, a raster display
    208, 156, 640, 480, 1, 4,               // its size, bits and planes
    -1, 80, 0, 0, 16, 0x23,                 // brushes, pens, (unused), fonts, colours, PDEVICE's size
    0, 0x22, 8, 0x2204, 1, 0x46d9,          // what it can draw: no curves; styled lines; only the lines of an area;
                                            // text clipped anywhere and made bold; clips to a rectangle; BitBlt, bitmaps
                                            // of more than 64 KB, saves parts of the screen, DIBs, fonts of Windows 3
    36, 36, 51, 102,                        // the shape of a pixel, and the length of a part of a broken line
    2080, 1560, 640, -480, 20800, 15600, 640, -480, // windows and viewports for the mapping modes: 0.1 mm, 0.01 mm,
    325, 325, 254, -254, 1625, 1625, 127, -127,     // 0.01 inches, 0.001 inches,
    2340, 2340, 127, -127,                          // 1/1440 inches
    96, 96, 4, 0,                           // pixels an inch; GDI has to call Enable for the first DC only
    0, 0, 0, 0, 0, 0, 0,                    // for printers, and a palette
};
constexpr W InformationSize = sizeof Information;
static_assert(InformationSize == 110);

// The trail of the mouse pointer: how the original keeps it is in docs/DRIVERS.md.
constexpr const char *TrailSection = "windows", *TrailKey = "MouseTrails";
constexpr int LongestTrail = 7;

void ReadTrail(Kernel &kernel)
{
    Display &display = kernel.drivers->display;
    if (const auto value = kernel.settings->Value(kernel.settings->PathOf("WIN.INI"), TrailSection, TrailKey))
        display.trail = std::clamp(std::atoi(value->c_str()), -LongestTrail, LongestTrail);
    display.screen->SetTrail(std::max(display.trail, 0));
}

W SetTrail(Kernel &kernel, int asked)
{
    enum
    {
        OnForNow = -3, // WIN.INI is not changed
        OffForNow,
        On,
        Off
    };
    Display &display = kernel.drivers->display;
    const int before = display.trail;
    if (asked > 0)
        display.trail = std::min(asked, LongestTrail);
    else if (asked == Off || asked == OffForNow)
        display.trail = -std::abs(before);
    else if (asked == On || asked == OnForNow)
        display.trail = std::abs(before);
    if (display.trail != before && asked >= On)
        kernel.settings->Write(kernel.settings->PathOf("WIN.INI"), TrailSection, TrailKey, std::to_string(display.trail));
    display.screen->SetTrail(std::max(display.trail, 0));
    return W(display.trail);
}

W Enable(Kernel &kernel, L device, W style, L, L, L)
{
    if (style & 1)
    {
        uint8_t *const at = kernel.guest.At(device, InformationSize);
        if (!at)
            return 0;
        const Screen &screen = *kernel.drivers->display.screen;
        for (unsigned i = 0; i < std::size(Information); ++i)
            Store16(at + i * 2, unsigned(Information[i]));
        const auto put = [&](InformationWord word, int value) { Store16(at + word * 2, unsigned(value)); };
        // The pixels are as large as a VGA's, however many there are.
        put(WidthInMillimetres, screen.Width() * Information[WidthInMillimetres] / Information[WidthInPixels]);
        put(HeightInMillimetres, screen.Height() * Information[HeightInMillimetres] / Information[HeightInPixels]);
        put(WidthInPixels, screen.Width());
        put(HeightInPixels, screen.Height());
        put(PixelBits, int(8 * screen.PixelBytes()));
        put(PlaneCount, 1);
        put(PenCount, -1);
        put(ColorCount, 32767);
        if (screen.HasPalette())
        {
            constexpr int CanUsePalettes = 0x100, CanStretch = 0x800;
            put(PenCount, int(VgaColors.size()));
            put(ColorCount, FixedColors);
            put(RasterAbilities, Information[RasterAbilities] | CanUsePalettes | CanStretch);
            put(PaletteColorCount, Screen::PaletteSize);
            put(FixedColorCount, FixedColors);
            put(PaletteBits, 18);
        }
        put(DeviceSize, Surface::DeviceSize);
        return InformationSize;
    }
    uint8_t *const at = kernel.guest.At(device, Surface::DeviceSize);
    if (!at)
        return 0;
    Surface::MakeDevice(at);
    ReadTrail(kernel);
    return 1;
}

void Disable(Kernel &, L) {}

// Without a place for the driver's colour, it was one of the driver's before.
L ColorInfo(Kernel &kernel, L device, L color, L place)
{
    const Screen &screen = *kernel.drivers->display.screen;
    if (!place)
        return RgbOfColor(screen, color);
    const Color ours = ColorOfRgb(screen, color);
    if (uint8_t *const at = kernel.guest.At(place, 4))
        Store32(at, ours);
    const Surface surface(kernel, device);
    return RgbOfColor(screen, surface.Mono() && !screen.HasPalette() ? (ours & WhiteOnMono ? White : Black) : ours);
}

// The lines of the six hatches, for the bits of a brush
constexpr uint8_t Hatches[][8] = {
    {0, 0, 0, 0, 0xff, 0, 0, 0},                      // horizontal
    {8, 8, 8, 8, 8, 8, 8, 8},                         // vertical
    {0x80, 0x40, 0x20, 0x10, 8, 4, 2, 1},             // falling
    {1, 2, 4, 8, 0x10, 0x20, 0x40, 0x80},             // rising
    {8, 8, 8, 8, 0xff, 8, 8, 8},                      // both
    {0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81}, // both, slanted
};
// With 256 colours, the straight lines are at the edge and not in the middle.
constexpr unsigned HatchAtEdge = 4;
constexpr bool HasStraightLines(unsigned hatch) { return hatch < 2 || hatch == 4; }

// Takes the pixels of a bitmap of 8 by 8 (or its part) into a brush.
void TakePattern(Kernel &kernel, uint32_t bitmap, Brush &brush)
{
    const Surface surface(kernel, bitmap);
    brush.kind = surface.Mono() ? Brush::TwoColors : Brush::ManyColors;
    for (int y = 0; y < 8; ++y)
    {
        std::array<uint8_t, 8 * Screen::ColorBytes> row;
        surface.Read(0, y, 8, row.data());
        for (unsigned x = 0; x < 8; ++x)
            if (surface.IsLight(&row[x * surface.PixelBytes()]))
                brush.lines[size_t(y)] = uint8_t(brush.lines[size_t(y)] | 0x80 >> x);
        if (!surface.Mono())
            std::copy_n(row.begin(), 8 * surface.PixelBytes(), &brush.pixels[size_t(y) * 8 * surface.PixelBytes()]);
    }
}

// So that the pattern begins at this place of the surface
void MovePattern(Brush &brush, unsigned right, unsigned down, unsigned pixel_bytes)
{
    const Brush before = brush;
    for (unsigned y = 0; y < 8; ++y)
    {
        const unsigned from = (y - down) % 8, shift = right % 8;
        brush.lines[y] = uint8_t(before.lines[from] >> shift | before.lines[from] << (8 - shift));
        for (unsigned x = 0; x < 8; ++x)
            std::copy_n(&before.pixels[(from * 8 + (x - right) % 8) * pixel_bytes], pixel_bytes,
                        &brush.pixels[(y * 8 + x) * pixel_bytes]);
    }
}

// Returns the size of the driver's own form of a pen or brush, or 0 if it has
// none. `out` null: only that.
W RealizeObject(Kernel &kernel, L, W kind, L in, L out, L origin)
{
    constexpr unsigned LogicalPenSize = 10, LogicalBrushSize = 12;
    const uint8_t *const at =
        kind == PenObject || kind == BrushObject ? kernel.guest.At(in, kind == PenObject ? LogicalPenSize : LogicalBrushSize) : nullptr;
    if (!at)
        return 0;
    const Screen &screen = *kernel.drivers->display.screen;
    if (kind == PenObject)
    {
        if (uint8_t *const to = out ? kernel.guest.At(out, sizeof(Pen)) : nullptr)
        {
            Pen pen;
            pen.style = Load16(at);
            pen.color = ColorOfRgb(screen, Load32(at + 6));
            std::memcpy(to, &pen, sizeof pen);
        }
        return sizeof(Pen);
    }
    Brush brush;
    const W style = Load16(at), hatch = Load16(at + 6);
    const uint32_t color = Load32(at + 2);
    const size_t size = style == PatternStyle || (style == SolidStyle && screen.HasPalette()) ? sizeof(Brush) : PlainBrushSize;
    uint8_t *const to = out ? kernel.guest.At(out, uint32_t(size)) : nullptr;
    if (!to)
        return W(size);
    brush.color = ColorOfRgb(screen, color);
    if (style == SolidStyle)
    {
        const uint32_t wanted = SwapRedAndBlue(color);
        brush.lines = Dither(wanted);
        if (screen.HasPalette() && !(brush.color & OfProgram) && FixedColor(brush.color % PaletteColors) != wanted)
        {
            brush.kind = Brush::Mixed;
            const std::array<uint8_t, 64> mixed = Mix(wanted);
            std::copy(mixed.begin(), mixed.end(), brush.pixels.begin());
        }
    }
    else if (style == HatchedStyle && hatch < std::size(Hatches))
    {
        brush.kind = Brush::Hatched;
        std::copy(std::begin(Hatches[hatch]), std::end(Hatches[hatch]), brush.lines.begin());
        brush.background = Load32(at + 8);
        if (screen.HasPalette() && HasStraightLines(hatch))
            MovePattern(brush, HatchAtEdge, HatchAtEdge, screen.PixelBytes());
    }
    else if (style == PatternStyle)
        TakePattern(kernel, color, brush);
    else if (style == HollowStyle)
        brush.kind = Brush::Hollow;
    else
        return 0;
    MovePattern(brush, origin & 0xffff, origin >> 16, screen.PixelBytes());
    std::memcpy(to, &brush, size);
    return W(size);
}

// Shows a program each pen or brush that the display has, those of a VGA,
// until its function says that it is enough.
W EnumObj(Kernel &kernel, L, W kind, L function, L data)
{
    static constexpr uint32_t levels[] = {255, 192, 128, 64, 0};
    std::vector<std::vector<uint8_t>> objects;
    const auto add = [&](W style, uint32_t color, W hatch) {
        // LOGPEN: style, width, colour; LOGBRUSH: style, colour, hatch
        std::vector<uint8_t> object(14);
        Store16(object.data(), style);
        Store32(&object[kind == PenObject ? 6 : 2], color);
        if (kind == BrushObject)
            Store16(&object[6], hatch);
        objects.push_back(object);
    };
    if (kind == PenObject)
    {
        for (W style = 0; style < 5; ++style)
            for (size_t color = VgaColors.size(); color--;)
                add(style, SwapRedAndBlue(VgaColors[color]), 0);
    }
    else if (kind == BrushObject)
    {
        for (const uint32_t red : levels)
            for (const uint32_t green : levels)
                for (const uint32_t blue : levels)
                    add(SolidStyle, red | green << 8 | blue << 16, 0);
        for (W hatch = std::size(Hatches); hatch--;)
            for (size_t color = VgaColors.size(); color--;)
                add(HatchedStyle, SwapRedAndBlue(VgaColors[color]), hatch);
    }
    W answer = 1;
    for (const std::vector<uint8_t> &object : objects)
    {
        const L place = kernel.Scratch({reinterpret_cast<const char *>(object.data()), object.size()});
        answer = W(kernel.CallGuest(function, kernel.guest.cpu.registers, {W(place >> 16), W(place), W(data >> 16), W(data)}));
        if (!answer)
            break;
    }
    return answer;
}

// There are no fonts of the device, which means: go on.
W EnumDFonts(Kernel &, L, L, L, L) { return 1; }

// GDI's Escape
W Control(Kernel &kernel, L, W function, L in, L)
{
    constexpr W QueryEscapeSupport = 8, MouseTrails = 39;
    const uint8_t *const at = kernel.guest.At(in, 2);
    if (!at || (function != QueryEscapeSupport && function != MouseTrails))
        return 0;
    const W asked = Load16(at);
    if (function == MouseTrails)
        return SetTrail(kernel, int16_t(asked));
    const int trail = kernel.drivers->display.trail;
    return asked == MouseTrails ? W(trail ? trail : 1) : W(asked == QueryEscapeSupport);
}

// For devices that keep bitmaps of their own; this one does not
W DeviceBitmap(Kernel &, L, W, L, L) { return 0; }
W CreateBitmap(Kernel &, L, W, L, L) { return 0; }
W DeviceMode(Kernel &, W, W, L, L) { return 0; }
W SetAttribute(Kernel &, L, W, L, L) { return 0; }

// --- for USER

W SaveScreenBitmap(Kernel &kernel, L rectangle, W command)
{
    enum : W { SaveBits, RestoreBits, IgnoreBits };
    Display &display = kernel.drivers->display;
    const Area area = LoadArea(kernel, rectangle, {});
    if (command == SaveBits)
        return display.Save(area);
    if (command == RestoreBits)
        return display.Restore(area);
    if (command == IgnoreBits)
        display.Forget();
    return 1;
}

// How far the mouse moves for a pixel, to the right and down
W Inquire(Kernel &kernel, L information)
{
    constexpr W Size = 4;
    if (uint8_t *const at = kernel.guest.At(information, Size))
    {
        Store16(at, 1);
        Store16(at + 2, 2);
    }
    return Size;
}

// CURSORSHAPE: the hot spot, width, height, bytes of a line, planes and bits;
// then the bits that stay (AND) and those that are turned over (XOR)
void SetCursor(Kernel &kernel, L shape)
{
    constexpr unsigned HeaderSize = 12;
    Screen::Pointer pointer;
    if (const uint8_t *const at = shape ? kernel.guest.At(shape, HeaderSize) : nullptr)
    {
        const unsigned width = Load16(at + 4), height = Load16(at + 6), line = Load16(at + 8);
        const uint8_t *const bits = kernel.guest.At(shape + HeaderSize, 2 * line * height);
        if (bits && width <= line * 8)
        {
            pointer.hot_x = Load16(at);
            pointer.hot_y = Load16(at + 2);
            pointer.width = int(width);
            pointer.height = int(height);
            for (unsigned y = 0; y < height; ++y)
                for (unsigned x = 0; x < width; ++x)
                {
                    const uint8_t *const byte = bits + y * line + x / 8;
                    pointer.kept.push_back(byte[0] & 0x80 >> x % 8 ? 0xff : 0);
                    pointer.inverted.push_back(byte[line * height] & 0x80 >> x % 8 ? 0xff : 0);
                }
        }
    }
    kernel.drivers->display.screen->SetPointer(pointer);
}

void MoveCursor(Kernel &kernel, W x, W y) { kernel.drivers->display.screen->MovePointer(int16_t(x), int16_t(y)); }

// Told at every tick, for drivers that draw the pointer themselves
void CheckCursor(Kernel &) {}

// For drivers that share the screen with DOS programs
void UserRepaintDisable(Kernel &, W) {}

} // namespace

void AddDisplayDriver(Exports &table)
{
    AddDrawingFunctions(table);
    AddTextFunctions(table);
    AddBitmapFunctions(table);
    AddPaletteFunctions(table);
    table.Add(2, "COLORINFO", ColorInfo);
    table.Add(3, "CONTROL", Control);
    table.Add(4, "DISABLE", Disable);
    table.Add(5, "ENABLE", Enable);
    table.Add(6, "ENUMDFONTS", EnumDFonts);
    table.Add(7, "ENUMOBJ", EnumObj);
    table.Add(10, "REALIZEOBJECT", RealizeObject);
    table.Add(13, "DEVICEMODE", DeviceMode);
    table.Add(16, "DEVICEBITMAP", DeviceBitmap);
    table.Add(18, "SETATTRIBUTE", SetAttribute);
    table.Add(20, "CREATEBITMAP", CreateBitmap);
    table.Add(92, "SAVESCREENBITMAP", SaveScreenBitmap);
    table.Add(101, "INQUIRE", Inquire);
    table.Add(102, "SETCURSOR", SetCursor);
    table.Add(103, "MOVECURSOR", MoveCursor);
    table.Add(104, "CHECKCURSOR", CheckCursor);
    table.Add(500, "USERREPAINTDISABLE", UserRepaintDisable);
}

} // namespace neo3x
