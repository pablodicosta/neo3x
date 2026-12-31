// SPDX-License-Identifier: GPL-2.0-or-later
// DISPLAY's functions for device-independent bitmaps: with 1, 4, 8 or 24 bits a
// pixel, their colours in a table, the lowest line first, and maybe compressed.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>
#include "cpu/bytes.h"
#include "drivers/display.h"
#include "drivers/drivers.h"
#include "drivers/raster.h"
#include "drivers/screen.h"
#include "drivers/surface.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

using W = uint16_t; // a word
using L = uint32_t; // a long or a far pointer

class Dib
{
  public:
    // From the BITMAPINFO; `bits` points to the line that is given first.
    static std::optional<Dib> Load(const Kernel &kernel, uint32_t info, uint32_t bits)
    {
        constexpr unsigned HeaderSize = 40;
        enum : uint32_t { Plain, Packed8, Packed4 };
        const uint8_t *const at = info ? kernel.guest.At(info, HeaderSize) : nullptr;
        if (!at)
            return {};
        Dib dib(kernel, bits);
        dib.table = info + Load32(at);
        dib.width = int(Load32(at + 4));
        dib.height = int(Load32(at + 8));
        dib.pixel_bits = Load16(at + 14);
        const uint32_t compression = Load32(at + 16);
        dib.packed = compression != Plain;
        const bool known = dib.pixel_bits == 1 || dib.pixel_bits == 4 || dib.pixel_bits == 8 || dib.pixel_bits == 24;
        const bool fits = !dib.packed || (compression == Packed8 && dib.pixel_bits == 8) || (compression == Packed4 && dib.pixel_bits == 4);
        if (!known || !fits || Load16(at + 12) != 1 || dib.width <= 0 || dib.width > MostPixels || dib.height <= 0 || dib.height > MostPixels)
            return {};
        dib.line_bytes = (unsigned(dib.width) * dib.pixel_bits + 31) / 32 * 4;
        dib.size = Load32(at + SizePlace);
        return dib;
    }

    static constexpr int MostPixels = 0x7fff;
    static constexpr unsigned SizePlace = 20; // in the header

    unsigned Colors() const { return pixel_bits <= 8 ? 1u << pixel_bits : 0; }
    uint8_t *Table(unsigned entries) const { return kernel->guest.At(table, entries * 4); }
    // `count` bytes of the data; null if there are not so many
    uint8_t *Bytes(uint32_t distance, unsigned count) const
    {
        return kernel->guest.ldt.Pointer(uint16_t(data >> 16), (data & 0xffff) + distance, count);
    }

    const Kernel *kernel;
    uint32_t table = 0, data; // far pointers
    int width = 0, height = 0;
    unsigned pixel_bits = 0, line_bytes = 0;
    uint32_t size = 0; // of the data; may be 0 when it is not packed
    bool packed = false;

  private:
    Dib(const Kernel &owner, uint32_t bits) : kernel(&owner), data(bits) {}
};

constexpr Color ColorOfBytes(const uint8_t *pixel) { return Color(pixel[0]) | Color(pixel[1]) << 8 | Color(pixel[2]) << 16; }

// The number of the nearest colour in the palette that the screen has now
class NearestNumber
{
  public:
    explicit NearestNumber(const Screen &shown) : screen(shown) {}
    uint8_t Of(uint32_t color)
    {
        if (!known || color != last)
        {
            uint32_t least = ~0u;
            for (unsigned i = 0; i < PaletteColors && least; ++i)
                if (const uint32_t distance = Distance(color, screen.PaletteColor(i)); distance < least)
                    least = distance, number = uint8_t(i);
            last = color;
            known = true;
        }
        return number;
    }

  private:
    const Screen &screen;
    bool known = false;
    uint32_t last = 0;
    uint8_t number = 0;
};

// Puts pixels of a DIB on a surface.
class DibPainter
{
  public:
    // `left`, `top`: the place of the whole DIB. Only what is in `area` is drawn.
    // `numbers`: for a screen with a palette, GDI has put a word in place of each
    // colour in the table: its number on the surface, or not 0 for white on a
    // monochrome one.
    DibPainter(Surface &surface, const Dib &source, int left, int top, const Area &area, bool numbers)
        : to(surface), dib(source), x(left), bottom(top + source.height - 1),
          inside(area.And({left, top, left + source.width, top + source.height}).And(surface.All())), pixel(surface.PixelBytes())
    {
        colors.resize(dib.Colors() * pixel);
        for (unsigned i = 0; i < dib.Colors(); ++i)
        {
            // The table may be shorter than it could be.
            const uint8_t *const entry = dib.kernel->guest.At(dib.table + i * (numbers ? 2 : 4), numbers ? 2 : 4);
            if (numbers)
                to.Fill(&colors[i], 1, entry && Load16(entry) ? entry[0] | WhiteOnMono : Black);
            else
                Put(&colors[i * pixel], entry ? ColorOfBytes(entry) : Black);
        }
    }

    // Lines that are not packed. Returns how many were in the area.
    int Lines(unsigned start, unsigned count)
    {
        int drawn = 0;
        std::vector<uint8_t> row(size_t(std::max(inside.Width(), 0)) * pixel);
        for (unsigned i = 0; i < count && !inside.Empty(); ++i)
        {
            const int64_t y = int64_t(bottom) - start - i;
            if (y < inside.top || y >= inside.bottom)
                continue;
            ++drawn;
            const auto first = unsigned(inside.left - x), end = unsigned(inside.right - x);
            const uint8_t *const line = dib.Bytes(i * dib.line_bytes, (end * dib.pixel_bits + 7) / 8);
            if (!line)
                break;
            for (unsigned at = first; at < end; ++at)
            {
                uint8_t *const pixels = &row[(at - first) * pixel];
                if (dib.pixel_bits == 24)
                    Put(pixels, ColorOfBytes(line + size_t(at) * 3));
                else
                    std::copy_n(&colors[Index(line, at) * pixel], pixel, pixels);
            }
            to.Write(inside.left, int(y), inside.Width(), row.data());
        }
        return drawn;
    }

    // Packed ones, from this line on
    void Packed(unsigned start)
    {
        enum : uint8_t { EndOfLine, EndOfBitmap, Jump };
        const uint32_t end = dib.size ? dib.size : ~0u;
        uint32_t at = 0;
        int column = 0;
        auto line = int64_t(start);
        while (at + 2 <= end)
        {
            const uint8_t *code = dib.Bytes(at, 2);
            if (!code)
                return;
            at += 2;
            const unsigned count = code[0], value = code[1];
            if (count)
            {
                for (unsigned i = 0; i < count; ++i)
                    Pixel(column++, line, dib.pixel_bits == 8 ? value : Half(value, i));
                continue;
            }
            if (value == EndOfBitmap)
                return;
            if (value == EndOfLine)
            {
                column = 0;
                ++line;
                continue;
            }
            const unsigned bytes = value == Jump ? 2 : (value * dib.pixel_bits + 15) / 16 * 2;
            if (!(code = dib.Bytes(at, bytes)))
                return;
            at += bytes;
            if (value == Jump)
            {
                column += code[0];
                line += code[1];
                continue;
            }
            for (unsigned i = 0; i < value; ++i)
                Pixel(column++, line, dib.pixel_bits == 8 ? code[i] : Half(code[i / 2], i));
        }
    }

  private:
    static unsigned Half(unsigned byte, unsigned number) { return number % 2 ? byte & 15 : byte >> 4; }
    unsigned Index(const uint8_t *line, unsigned at) const
    {
        switch (dib.pixel_bits)
        {
        case 1: return line[at / 8] >> (7 - at % 8) & 1;
        case 4: return Half(line[at / 2], at);
        default: return line[at];
        }
    }
    void Put(uint8_t *pixels, uint32_t color) const
    {
        if (to.HasNumbers())
            to.Fill(pixels, 1, nearest.Of(color));
        else
            to.Fill(pixels, 1, color | (to.Mono() && IsNearWhite(color) ? WhiteOnMono : 0));
    }
    void Pixel(int column, int64_t line, unsigned index)
    {
        const int64_t y = bottom - line;
        if (x + column >= inside.left && x + column < inside.right && y >= inside.top && y < inside.bottom)
            to.Write(x + column, int(y), 1, &colors[index * pixel]);
    }

    Surface &to;
    const Dib &dib;
    mutable NearestNumber nearest{*dib.kernel->drivers->display.screen};
    int x, bottom; // of the DIB
    Area inside;
    size_t pixel;                // bytes, on the surface
    std::vector<uint8_t> colors; // in its form
};

// The same for a screen with a palette, where GDI knows the colours: `table` has a
// byte for each number of a colour, the one that the DIB has for it.
bool TakeLinesOfNumbers(const Surface &from, const Dib &dib, unsigned start, unsigned count, const uint8_t *table)
{
    const int width = std::min(dib.width, from.Width());
    std::vector<uint8_t> row(size_t(width) * from.PixelBytes());
    for (unsigned i = 0; i < count; ++i)
    {
        uint8_t *const line = dib.Bytes(i * dib.line_bytes, dib.line_bytes);
        if (!line)
            return false;
        std::fill_n(line, (unsigned(width) * dib.pixel_bits + 7) / 8, uint8_t(0)); // the rest of the line stays
        from.Read(0, dib.height - 1 - int(start + i), width, row.data());
        for (unsigned x = 0; x < unsigned(width); ++x)
        {
            const unsigned index = table[row[x]];
            uint8_t &byte = line[x * dib.pixel_bits / 8];
            byte = uint8_t(byte | index << (8 - dib.pixel_bits - x * dib.pixel_bits % 8));
        }
    }
    return true;
}

// Gives a program the lines of a surface, and the colours that they are in.
bool TakeLines(const Surface &from, const Dib &dib, unsigned start, unsigned count)
{
    const unsigned entries = dib.Colors();
    if (entries)
    {
        uint8_t *const table = dib.Table(entries);
        if (!table)
            return false;
        for (unsigned i = 0; i < entries; ++i)
        {
            Color color = i == entries - 1 ? White : Black; // all that a monochrome one needs
            if (!from.Mono() && entries > 2)
                color = entries == 16 ? VgaColors[i] : TableColor(i);
            Store32(table + size_t(i) * 4, color & 0xffffff);
        }
    }
    const int width = std::min(dib.width, from.Width());
    std::vector<uint8_t> row(size_t(width) * from.PixelBytes());
    for (unsigned i = 0; i < count; ++i)
    {
        uint8_t *const line = dib.Bytes(i * dib.line_bytes, dib.line_bytes);
        if (!line)
            return false;
        if (entries)
            std::fill_n(line, dib.line_bytes, uint8_t(0));
        from.Read(0, dib.height - 1 - int(start + i), width, row.data());
        for (unsigned x = 0; x < unsigned(width); ++x)
        {
            Color color = from.ColorOf(&row[x * from.PixelBytes()]);
            if (from.HasNumbers())
                color = from.RgbOfNumber(color);
            if (!entries)
            {
                for (unsigned part = 0; part < 3; ++part)
                    line[x * 3 + part] = uint8_t(color >> part * 8);
                continue;
            }
            unsigned index = color & WhiteOnMono ? entries - 1 : 0;
            if (!from.Mono() && entries > 2)
                index = entries == 16 ? NearestVgaColor(color) : NearestTableColor(color);
            uint8_t &byte = line[x * dib.pixel_bits / 8];
            byte = uint8_t(byte | index << (8 - dib.pixel_bits - x * dib.pixel_bits % 8));
        }
    }
    return true;
}

// Between a bitmap and a DIB whose upper left corners are at the same place.
// Returns the number of lines, or 1 for a packed one.
W DeviceBitmapBits(Kernel &kernel, L bitmap, W get, W start, W count, L bits, L info, L, L table)
{
    const std::optional<Dib> dib = Dib::Load(kernel, info, bits);
    if (!dib)
        return 0;
    if (get)
        Store32(kernel.guest.At(info + Dib::SizePlace, 4), dib->line_bytes * unsigned(dib->height));
    if (!bits)
        return count;
    Surface surface(kernel, bitmap);
    if (start >= dib->height)
        return 0;
    const auto lines = W(std::min<int>(count, dib->height - start));
    if (get)
    {
        const uint8_t *const numbers = surface.HasNumbers() && dib->Colors() && table ? kernel.guest.At(table, PaletteColors) : nullptr;
        const bool taken = !dib->packed && (numbers ? TakeLinesOfNumbers(surface, *dib, start, lines, numbers) : TakeLines(surface, *dib, start, lines));
        return taken ? lines : 0;
    }
    DibPainter painter(surface, *dib, 0, 0, surface.All(), kernel.drivers->display.screen->HasPalette());
    if (!dib->packed)
        return painter.Lines(start, lines), lines;
    painter.Packed(start);
    return 1;
}

// Part of a DIB to a place where the whole one has its upper left corner at x, y
W SetDIBitsToDevice(Kernel &kernel, L device, W x, W y, W start, W count, L clip, L, L bits, L info, L)
{
    const std::optional<Dib> dib = bits ? Dib::Load(kernel, info, bits) : std::nullopt;
    if (!dib)
        return 0;
    Surface surface(kernel, device);
    DibPainter painter(surface, *dib, int16_t(x), int16_t(y), LoadArea(kernel, clip, surface.All()), kernel.drivers->display.screen->HasPalette());
    if (!dib->packed)
        return W(painter.Lines(start, count));
    painter.Packed(start);
    return 1;
}

} // namespace

void AddBitmapFunctions(Exports &table)
{
    table.Add(19, "DEVICEBITMAPBITS", DeviceBitmapBits);
    table.Add(21, "DIBSCREENBLT", SetDIBitsToDevice);
}

} // namespace neo3x
