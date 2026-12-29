// SPDX-License-Identifier: GPL-2.0-or-later
// DISPLAY's functions for text. GDI brings the letters: a font of Windows 3.x
// in memory, with their pictures as pixels (TrueType fonts too). A picture is
// stored in columns of 8 pixels, from the left, each from the top down.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>
#include "cpu/bytes.h"
#include "drivers/display.h"
#include "drivers/raster.h"
#include "drivers/surface.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

using W = uint16_t; // a word
using L = uint32_t; // a long or a far pointer

constexpr L Failed = 0x80000000;

class Font
{
  public:
    // `info` points to the FONTINFO, which is a part of the font's header;
    // `form` is the TEXTXFORM: how the text shall look.
    static std::optional<Font> Load(const Kernel &kernel, uint32_t info, uint32_t form)
    {
        constexpr unsigned InfoSize = 0x21, FormSize = 10, Bold = 700;
        const uint8_t *const at = info ? kernel.guest.At(info, InfoSize) : nullptr;
        if (!at)
            return {};
        Font font(kernel, info - InfoPlace);
        font.first = at[0x1d];
        font.last = at[0x1e];
        font.other = at[0x1f];
        font.gap = at[0x20];
        font.height = Load16(at + 0x16);
        const uint8_t *const wanted = form ? kernel.guest.At(form, FormSize) : nullptr;
        font.bold = wanted && Load16(wanted + 8) >= Bold && Load16(at + 0x11) < Bold;
        return font;
    }

    struct Letter
    {
        int width = 0;
        uint32_t picture = 0; // from the font's start
        bool is_break = false, is_missing = false;
    };
    Letter Find(uint8_t code) const
    {
        constexpr unsigned TablePlace = 0x94, EntrySize = 6;
        Letter letter;
        letter.is_missing = code < first || code > last;
        const unsigned number = letter.is_missing ? other : code - first;
        if (const uint8_t *const entry = Bytes(TablePlace + number * EntrySize, EntrySize))
        {
            letter.width = Load16(entry);
            letter.picture = Load32(entry + 2);
        }
        letter.is_break = code == first + gap;
        return letter;
    }
    // Eight pixels of a letter
    uint8_t Pixels(const Letter &letter, unsigned column, int row) const
    {
        const uint8_t *const at = Bytes(letter.picture + column * unsigned(height) + unsigned(row), 1);
        return at ? *at : 0;
    }

    int height = 0;
    bool bold = false; // the driver has to make the letters bold

  private:
    static constexpr uint32_t InfoPlace = 0x42;
    Font(const Kernel &owner, uint32_t place) : kernel(&owner), start(place) {}
    const uint8_t *Bytes(uint32_t distance, unsigned size) const
    {
        return kernel->guest.ldt.Pointer(uint16_t(start >> 16), (start & 0xffff) + distance, size);
    }

    const Kernel *kernel;
    uint32_t start; // far pointer
    unsigned first = 0, last = 0, other = 0, gap = 0; // the last two count from the first
};

// The letters of a line of text, each at its place
struct Line
{
    struct Place
    {
        Font::Letter letter;
        int x;
    };
    std::vector<Place> places;
    int width = 0;
    int break_error = 0;
};

// `widths`: the caller's, one for each letter, or null
std::optional<Line> SetLine(const Kernel &kernel, const Font &font, uint32_t text, unsigned count, uint32_t widths, const DrawMode &mode,
                            bool only_measures)
{
    Line line;
    line.break_error = mode.break_error;
    if (!count)
        return line;
    const uint8_t *const letters = kernel.guest.At(text, count);
    const uint8_t *const wanted = widths ? kernel.guest.At(widths, count * 2) : nullptr;
    if (!letters || (widths && !wanted))
        return {};
    int x = 0;
    for (unsigned i = 0; i < count; ++i)
    {
        const Font::Letter letter = font.Find(letters[i]);
        line.places.push_back({letter, x});
        if (wanted)
        {
            line.width = x + letter.width;
            x += int16_t(Load16(wanted + i * 2));
            continue;
        }
        const int right = x + letter.width + font.bold;
        x = right + mode.letter_extra;
        // The original counts letters that the font does not have as breaks, but
        // only when it measures.
        if (mode.extra && (letter.is_break || (only_measures && letter.is_missing)))
        {
            // What does not divide evenly goes to some of the breaks.
            x += mode.break_extra;
            line.break_error -= mode.break_rest;
            if (mode.break_rest && line.break_error <= 0)
            {
                ++x;
                line.break_error += mode.breaks;
            }
        }
        line.width = std::max(x, right) + font.bold;
    }
    return line;
}

void DrawLetters(Surface &to, const Area &area, int x, int y, const Font &font, const Line &line, const DrawMode &mode)
{
    const size_t size = to.PixelBytes();
    std::vector<uint8_t> pixels(size_t(area.Width()) * size), marks(size_t(area.Width()));
    uint8_t ink[4];
    to.Fill(ink, 1, mode.text);
    for (int at = area.top; at < area.bottom; ++at)
    {
        std::fill(marks.begin(), marks.end(), uint8_t(0));
        for (const Line::Place &place : line.places)
        {
            const int left = x + place.x - area.left;
            if (left >= area.Width() || left + place.letter.width + font.bold <= 0)
                continue;
            unsigned bits = 0;
            for (int column = 0; column < place.letter.width; ++column, bits <<= 1)
            {
                if (column % 8 == 0)
                    bits = font.Pixels(place.letter, unsigned(column) / 8, at - y);
                if (bits & 0x80)
                    for (int mark = left + column; mark <= left + column + font.bold; ++mark)
                        if (mark >= 0 && mark < area.Width())
                            marks[size_t(mark)] = 1;
            }
        }
        if (mode.opaque)
            to.Fill(pixels.data(), area.Width(), mode.background);
        else
            to.Read(area.left, at, area.Width(), pixels.data());
        for (size_t i = 0; i < marks.size(); ++i)
            if (marks[i])
                std::copy_n(ink, size, &pixels[i * size]);
        to.Write(area.left, at, area.Width(), pixels.data());
    }
}

// With a negative count it only measures: the height in the high word, the
// width in the low one.
L ExtTextOut(Kernel &kernel, L device, W to_x, W to_y, L clip, L text, W letters, L font_info, L draw_mode, L form, L widths, L box,
             W options)
{
    constexpr W FillBox = 2, ClipToBox = 4;
    constexpr W Copy = 13;
    const std::optional<Font> font = Font::Load(kernel, font_info, form);
    if (!font)
        return Failed;
    DrawMode mode = LoadDrawMode(kernel, draw_mode);
    const int count = int16_t(letters);
    const std::optional<Line> line = SetLine(kernel, *font, text, unsigned(count < 0 ? -count : count), widths, mode, count < 0);
    if (!line)
        return Failed;
    if (count < 0)
    {
        if (uint8_t *const at = draw_mode ? kernel.guest.At(draw_mode + DrawMode::BreakErrorPlace, 2) : nullptr)
            Store16(at, unsigned(line->break_error));
        return L(font->height) << 16 | (unsigned(line->width) & 0xffff);
    }
    Surface to(kernel, device);
    Area inside = LoadArea(kernel, clip, to.All()).And(to.All());
    if (box && options & ClipToBox)
        inside = inside.And(LoadArea(kernel, box, inside));
    if (box && options & FillBox)
    {
        const Brush brush = BrushOf(mode.background);
        Painter(to, RopOfMode(Copy), &brush, mode).Paint(LoadArea(kernel, box, {}).And(inside));
    }
    const int x = int16_t(to_x), y = int16_t(to_y);
    const Area area = Area{x, y, x + line->width, y + font->height}.And(inside);
    if (!area.Empty())
        DrawLetters(to, area, x, y, *font, *line, mode);
    return 0;
}

L StrBlt(Kernel &kernel, L device, W x, W y, L clip, L text, W count, L font, L mode, L form)
{
    return ExtTextOut(kernel, device, x, y, clip, text, count, font, mode, form, 0, 0, 0);
}

W GetCharWidth(Kernel &kernel, L, L buffer, W first, W last, L font_info, L, L form)
{
    const std::optional<Font> font = Font::Load(kernel, font_info, form);
    const unsigned count = last >= first ? last - first + 1u : 0;
    uint8_t *const to = count ? kernel.guest.At(buffer, count * 2) : nullptr;
    if (!font || !to)
        return 0;
    for (unsigned i = 0; i < count; ++i)
        Store16(to + i * 2, unsigned(font->Find(uint8_t(first + i)).width + 2 * font->bold));
    return 1;
}

} // namespace

void AddTextFunctions(Exports &table)
{
    table.Add(11, "STRBLT", StrBlt);
    table.Add(14, "EXTTEXTOUT", ExtTextOut);
    table.Add(15, "GETCHARWIDTH", GetCharWidth);
    // The same for a program that calls the driver itself
    table.Add(400, "PEXTTEXTOUT", ExtTextOut);
    table.Add(401, "PSTRBLT", StrBlt);
    table.Add(402, "REXTTEXTOUT", ExtTextOut);
    table.Add(403, "RSTRBLT", StrBlt);
}

} // namespace neo3x
