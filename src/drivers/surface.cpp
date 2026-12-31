// SPDX-License-Identifier: GPL-2.0-or-later
#include "drivers/surface.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include "cpu/bytes.h"
#include "drivers/display.h"
#include "drivers/drivers.h"
#include "drivers/raster.h"
#include "drivers/screen.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

// PBITMAP
constexpr unsigned BitmapWidth = 2, BitmapHeight = 4, BitmapLineBytes = 6, BitmapPlanes = 8, BitmapPixelBits = 9, BitmapBits = 10,
                   BitmapSegmentStep = 22, BitmapSegmentLines = 24, BitmapSize = 32;
// The first word is 0 in a PBITMAP.
constexpr uint16_t DeviceType = 0x2000, DeviceMark = 0x3358;

int Signed(const uint8_t *at) { return int16_t(Load16(at)); }

} // namespace

Area Area::And(const Area &other) const
{
    return {std::max(left, other.left), std::max(top, other.top), std::min(right, other.right), std::min(bottom, other.bottom)};
}

Area LoadArea(const Kernel &kernel, uint32_t pointer, const Area &otherwise)
{
    const uint8_t *const at = pointer ? kernel.guest.At(pointer, 8) : nullptr;
    return at ? Area{Signed(at), Signed(at + 2), Signed(at + 4), Signed(at + 6)} : otherwise;
}

Color ColorOfRgb(const Screen &screen, uint32_t rgb)
{
    const uint32_t color = SwapRedAndBlue(rgb);
    if (!screen.HasPalette())
        return color | (IsNearWhite(color) ? WhiteOnMono : 0);
    constexpr unsigned MarkOfNumber = 0xff;
    const bool of_program = rgb >> 24 == MarkOfNumber;
    const unsigned number = of_program ? rgb % PaletteColors : NearestFixedColor(color);
    return number | (number ? WhiteOnMono : 0) | (of_program ? OfProgram : 0);
}

uint32_t RgbOfColor(const Screen &screen, Color color)
{
    return SwapRedAndBlue(screen.HasPalette() ? screen.PaletteColor(color % PaletteColors) : color);
}

DrawMode LoadDrawMode(const Kernel &kernel, uint32_t pointer)
{
    constexpr unsigned Size = 24;
    constexpr uint16_t Opaque = 2;
    DrawMode mode;
    const uint8_t *const at = pointer ? kernel.guest.At(pointer, Size) : nullptr;
    if (!at)
        return mode;
    mode.mix = Load16(at);
    mode.opaque = Load16(at + 2) == Opaque;
    mode.background = Load32(at + 4);
    mode.text = Load32(at + 8);
    mode.extra = Signed(at + 12);
    mode.break_extra = Signed(at + 14);
    mode.break_error = Signed(at + DrawMode::BreakErrorPlace);
    mode.break_rest = Signed(at + 18);
    mode.breaks = Signed(at + 20);
    mode.letter_extra = Signed(at + 22);
    return mode;
}

Brush BrushOf(Color color)
{
    Brush brush;
    brush.color = color;
    brush.lines.fill(color & WhiteOnMono ? 0xff : 0);
    return brush;
}

void Surface::MakeDevice(uint8_t *device)
{
    Store16(device, DeviceType);
    Store16(device + 2, DeviceMark);
}

Surface::Surface(Kernel &owner, uint32_t device) : kernel(owner), pixel_bytes(owner.drivers->display.screen->PixelBytes())
{
    const uint8_t *const at = kernel.guest.At(device, DeviceSize);
    if (at && Load16(at) == DeviceType && Load16(at + 2) == DeviceMark)
    {
        screen = kernel.drivers->display.screen.get();
        drawing = std::make_unique<Screen::Drawing>(*screen);
        width = screen->Width();
        height = screen->Height();
        return;
    }
    const uint8_t *const bitmap = at && !Load16(at) ? kernel.guest.At(device, BitmapSize) : nullptr;
    if (!bitmap)
        return;
    const unsigned planes = bitmap[BitmapPlanes], pixel_bits = bitmap[BitmapPixelBits];
    if (planes != 1 || (pixel_bits != 1 && pixel_bits != 8 * pixel_bytes))
        return; // no driver of ours made it
    mono = pixel_bits == 1;
    width = Load16(bitmap + BitmapWidth);
    height = Load16(bitmap + BitmapHeight);
    line_bytes = Load16(bitmap + BitmapLineBytes);
    bits = Load32(bitmap + BitmapBits);
    if (Load16(bitmap + BitmapSegmentStep))
        segment_lines = Load16(bitmap + BitmapSegmentLines);
}

// Some bytes of a line; null if they are not all in memory
uint8_t *Surface::Bytes(int y, unsigned first, unsigned count) const
{
    if (screen)
        return screen->Row(y) + first;
    const unsigned segment = segment_lines ? unsigned(y) / segment_lines : 0;
    const unsigned line = segment_lines ? unsigned(y) % segment_lines : unsigned(y);
    return kernel.guest.ldt.Pointer(uint16_t((bits >> 16) + segment * 8), (bits & 0xffff) + line * line_bytes + first, count);
}

void Surface::Read(int x, int y, int count, uint8_t *pixels) const
{
    const size_t size = PixelBytes();
    const int from = std::max(x, 0), to = std::min(x + count, width);
    if (y < 0 || y >= height || from >= to)
    {
        std::memset(pixels, 0, size_t(count) * size);
        return;
    }
    std::memset(pixels, 0, size_t(from - x) * size);
    std::memset(pixels + size_t(to - x) * size, 0, size_t(x + count - to) * size);
    pixels += size_t(from - x) * size;
    if (!mono)
    {
        const size_t bytes = size_t(to - from) * size;
        if (const uint8_t *line = Bytes(y, unsigned(from) * pixel_bytes, unsigned(bytes)))
            std::memcpy(pixels, line, bytes);
        else
            std::memset(pixels, 0, bytes);
        return;
    }
    const unsigned first = unsigned(from) / 8;
    const uint8_t *const line = Bytes(y, first, unsigned(to - 1) / 8 - first + 1);
    for (auto at = unsigned(from); at < unsigned(to); ++at)
        *pixels++ = line && line[at / 8 - first] & 0x80 >> (at % 8) ? 0xff : 0;
}

void Surface::Write(int x, int y, int count, const uint8_t *pixels)
{
    if (!mono)
    {
        const size_t bytes = size_t(count) * PixelBytes();
        if (uint8_t *line = Bytes(y, unsigned(x) * pixel_bytes, unsigned(bytes)))
            std::memcpy(line, pixels, bytes);
        return;
    }
    const unsigned first = unsigned(x) / 8, end = unsigned(x + count);
    uint8_t *const line = Bytes(y, first, (end - 1) / 8 - first + 1);
    for (auto at = unsigned(x); line && at < end; ++at)
    {
        const unsigned bit = 0x80 >> (at % 8);
        uint8_t &byte = line[at / 8 - first];
        byte = uint8_t(*pixels++ ? byte | bit : byte & ~bit);
    }
}

void Surface::TakeNumbers(uint8_t *row, int count) const
{
    std::for_each_n(row, count, [&](uint8_t &number) { number = kernel.drivers->display.numbers[number]; });
}

void Surface::GiveNumbers(uint8_t *row, int count) const
{
    std::for_each_n(row, count, [&](uint8_t &number) { number = kernel.drivers->display.numbers_back[number]; });
}

void Surface::Fill(uint8_t *pixels, int count, Color color) const
{
    if (mono)
    {
        std::memset(pixels, color & WhiteOnMono ? 0xff : 0, size_t(count));
        return;
    }
    if (pixel_bytes == 1)
    {
        const uint8_t number = uint8_t(color);
        std::memset(pixels, screen && color & OfProgram ? kernel.drivers->display.numbers[number] : number, size_t(count));
        return;
    }
    for (int i = 0; i < count; ++i)
        for (unsigned part = 0; part < Screen::ColorBytes; ++part)
            *pixels++ = uint8_t(color >> part * 8);
}

Color Surface::ColorOf(const uint8_t *pixel) const
{
    if (mono)
        return *pixel ? White : Black;
    if (pixel_bytes == 1)
        return *pixel | (*pixel ? WhiteOnMono : 0) | (screen ? 0 : OfProgram);
    const Color color = pixel[0] | Color(pixel[1]) << 8 | Color(pixel[2]) << 16;
    return color | (IsNearWhite(color) ? WhiteOnMono : 0);
}

uint32_t Surface::RgbOfNumber(Color number) const
{
    const Display &display = kernel.drivers->display;
    const auto own = uint8_t(number);
    return display.screen->PaletteColor(number & OfProgram ? display.numbers[own] : own);
}

bool Surface::IsLight(const uint8_t *pixel) const
{
    const Color color = ColorOf(pixel);
    return HasNumbers() ? IsNearWhite(RgbOfNumber(color)) : (color & WhiteOnMono) != 0;
}

// Puts the row into `brushed`, and which of its pixels count into `mask`.
void Painter::MakePattern(int x, int y, int count)
{
    const size_t size = to.PixelBytes();
    std::array<uint8_t, 8 * Screen::ColorBytes> eight;
    const uint8_t line = pattern->lines[unsigned(y) % 8];
    const bool two = pattern->kind == Brush::Hatched || pattern->kind == Brush::TwoColors;
    if (two || (to.Mono() && pattern->kind != Brush::Hollow))
    {
        Color one = White, zero = Black;
        if (pattern->kind == Brush::Hatched)
            one = pattern->color, zero = pattern->background;
        else if (two && !(to.Mono() && to.OfPaletteScreen())) // from monochrome to monochrome nothing changes
            one = draw_mode.background, zero = draw_mode.text;
        for (unsigned i = 0; i < 8; ++i)
            to.Fill(&eight[i * size], 1, line & 0x80 >> i ? one : zero);
    }
    else if (pattern->kind == Brush::ManyColors || pattern->kind == Brush::Mixed)
    {
        std::copy_n(&pattern->pixels[unsigned(y) % 8 * 8 * size], 8 * size, eight.begin());
        if (to.HasNumbers() && to.IsScreen() && pattern->kind == Brush::ManyColors)
            to.TakeNumbers(eight.data(), 8);
    }
    else
        to.Fill(eight.data(), 8, pattern->color);
    brushed.resize(size_t(count) * size);
    for (int i = 0; i < count; ++i)
        std::copy_n(&eight[unsigned(x + i) % 8 * size], size, &brushed[size_t(i) * size]);
    if (!with_gaps)
        return;
    mask.resize(brushed.size());
    for (int i = 0; i < count; ++i)
        std::fill_n(&mask[size_t(i) * size], size, uint8_t(line & 0x80 >> unsigned(x + i) % 8 ? 0xff : 0));
}

void Painter::Row(int x, int y, int count, const uint8_t *source)
{
    if (count <= 0 || (pattern && pattern->kind == Brush::Hollow))
        return;
    if (pattern)
        MakePattern(x, y, count);
    before.resize(size_t(count) * to.PixelBytes());
    if (with_gaps || UsesDestination(operation))
        to.Read(x, y, count, before.data());
    result = before;
    Combine(operation, pattern ? brushed.data() : nullptr, source, result.data(), result.size());
    if (with_gaps)
        for (size_t i = 0; i < result.size(); ++i)
            result[i] = uint8_t((result[i] & mask[i]) | (before[i] & ~mask[i]));
    to.Write(x, y, count, result.data());
}

void Painter::Paint(const Area &area)
{
    const Area inside = area.And(to.All());
    for (int y = inside.top; y < inside.bottom; ++y)
        Row(inside.left, y, inside.Width(), nullptr);
}

} // namespace neo3x
