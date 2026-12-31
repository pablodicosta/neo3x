// SPDX-License-Identifier: GPL-2.0-or-later
// DISPLAY's functions for areas, lines and pixels.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <vector>
#include "cpu/bytes.h"
#include "drivers/display.h"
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

constexpr L Failed = 0x80000000;

std::optional<Brush> LoadBrush(const Kernel &kernel, uint32_t pointer)
{
    const uint8_t *const at = pointer ? kernel.guest.At(pointer, PlainBrushSize) : nullptr;
    if (!at)
        return {};
    Brush brush;
    std::memcpy(static_cast<void *>(&brush), at, PlainBrushSize);
    const uint8_t *const whole = brush.kind == Brush::ManyColors || brush.kind == Brush::Mixed ? kernel.guest.At(pointer, sizeof brush) : nullptr;
    if (whole)
        std::memcpy(&brush, whole, sizeof brush);
    return brush;
}

// Rows of one surface in the form of another. From monochrome to colour, 0 is
// the colour of the text and 1 that of the background; the other way, only the
// background's becomes 1.
class Source
{
  public:
    Source(const Surface &surface, const Surface &target, const DrawMode &mode) : from(surface), to(target)
    {
        to.Fill(text.data(), 1, mode.text);
        to.Fill(background.data(), 1, mode.background);
        from.Fill(searched.data(), 1, mode.background);
    }
    const uint8_t *Row(int x, int y, int count)
    {
        const size_t size = from.PixelBytes(), wanted = to.PixelBytes();
        read.resize(size_t(count) * size);
        from.Read(x, y, count, read.data());
        if (from.HasNumbers() && to.HasNumbers() && from.IsScreen() != to.IsScreen())
            to.IsScreen() ? to.TakeNumbers(read.data(), count) : to.GiveNumbers(read.data(), count);
        if (from.Mono() == to.Mono())
            return read.data();
        converted.resize(size_t(count) * wanted);
        for (size_t i = 0; i < size_t(count); ++i)
        {
            const uint8_t *const pixel = &read[i * size];
            if (from.Mono())
                std::memcpy(&converted[i * wanted], *pixel ? background.data() : text.data(), wanted);
            else
                converted[i] = std::memcmp(pixel, searched.data(), size) ? 0 : 0xff;
        }
        return converted.data();
    }

  private:
    using Pixel = std::array<uint8_t, Screen::ColorBytes>;
    const Surface &from, &to;
    Pixel text = {}, background = {}, searched = {};
    std::vector<uint8_t> read, converted;
};

W BitBlt(Kernel &kernel, L to_device, W to_x, W to_y, L from_device, W from_x, W from_y, W width, W height, L operation, L brush, L mode)
{
    const auto rop = Rop(operation >> 16);
    const DrawMode draw_mode = LoadDrawMode(kernel, mode);
    const std::optional<Brush> pattern = LoadBrush(kernel, brush);
    if (UsesPattern(rop) && !pattern)
        return 0;
    Surface to(kernel, to_device);
    const int x = int16_t(to_x), y = int16_t(to_y);
    const Area wanted = Area{x, y, x + width, y + height}.And(to.All());
    Painter painter(to, rop, pattern ? &*pattern : nullptr, draw_mode);
    if (!UsesSource(rop))
    {
        painter.Paint(wanted);
        return 1;
    }
    if (!from_device)
        return 0;
    const Surface from(kernel, from_device);
    Source source(from, to, draw_mode);
    const int right = int16_t(from_x) - x, down = int16_t(from_y) - y;
    // Where the source has nothing, the target stays as it is.
    const Area area = wanted.And(from.All().Moved(-right, -down));
    if (area.Empty())
        return 1;
    // Within one surface, no row may be written before it is read.
    const bool from_bottom = from.SameAs(to) && down < 0;
    for (int row = 0; row < area.Height(); ++row)
    {
        const int line = from_bottom ? area.bottom - 1 - row : area.top + row;
        painter.Row(area.left, line, area.Width(), source.Row(area.left + right, line + down, area.Width()));
    }
    return 1;
}

// Only for a screen with a palette, and from colours to colours: GDI can stretch
// for a driver, but knows only the numbers in the program's palette then, and
// loses the colours that never change. It does the rest. It does not say whether
// the program wants lines that fall together to be mixed.
W StretchBlt(Kernel &kernel, L to_device, W to_x, W to_y, W to_width, W to_height, L from_device, W from_x, W from_y, W from_width, W from_height,
             L operation, L brush, L mode, L clip)
{
    constexpr W LetGdiDoIt = 0xffff;
    const auto rop = Rop(operation >> 16);
    const DrawMode draw_mode = LoadDrawMode(kernel, mode);
    const std::optional<Brush> pattern = LoadBrush(kernel, brush);
    // When it is mirrored, GDI makes the size of the source negative, and gives its end.
    const int width = int16_t(to_width), height = int16_t(to_height), columns = int16_t(from_width), rows = int16_t(from_height);
    if (!UsesSource(rop) || (UsesPattern(rop) && !pattern) || !from_device || width <= 0 || height <= 0 || !columns || !rows)
        return LetGdiDoIt;
    const Surface from(kernel, from_device);
    Surface to(kernel, to_device);
    if (!from.HasNumbers() || !to.HasNumbers() || from.SameAs(to))
        return LetGdiDoIt;
    const int wide = std::abs(columns), high = std::abs(rows);
    const int first = int16_t(from_x) + std::min(columns, 0), upper = int16_t(from_y) + std::min(rows, 0);
    std::vector<int> across = Stretch(wide, width, Along::Row), down = Stretch(high, height, Along::Column);
    if (columns < 0)
        for (int &column : across)
            column = wide - 1 - column;
    if (rows < 0)
        std::reverse(down.begin(), down.end());
    const int left = int16_t(to_x), top = int16_t(to_y);
    const Area area = Area{left, top, left + width, top + height}.And(LoadArea(kernel, clip, to.All())).And(to.All());
    if (area.Empty())
        return 1;
    Source source(from, to, draw_mode);
    Painter painter(to, rop, pattern ? &*pattern : nullptr, draw_mode);
    std::vector<uint8_t> stretched(size_t(area.Width()));
    for (int y = area.top; y < area.bottom; ++y)
    {
        const uint8_t *const read = source.Row(first, upper + down[size_t(y - top)], wide);
        for (int x = area.left; x < area.right; ++x)
            stretched[size_t(x - area.left)] = read[across[size_t(x - left)]];
        painter.Row(area.left, y, area.Width(), stretched.data());
    }
    return 1;
}

// The frame of a window that is being moved: along the inner edge of an area
W FastBorder(Kernel &kernel, L rectangle, W side_width, W end_height, L operation, L device, L brush, L mode, L clip)
{
    const auto rop = Rop(operation >> 16);
    const DrawMode draw_mode = LoadDrawMode(kernel, mode);
    const std::optional<Brush> pattern = LoadBrush(kernel, brush);
    const Area area = LoadArea(kernel, rectangle, {});
    Surface to(kernel, device);
    if (UsesSource(rop) || (UsesPattern(rop) && !pattern) || area.Empty())
        return 0;
    const Area inside = LoadArea(kernel, clip, to.All());
    Painter painter(to, rop, pattern ? &*pattern : nullptr, draw_mode);
    const Area hole = {area.left + side_width, area.top + end_height, area.right - side_width, area.bottom - end_height};
    if (hole.Empty())
    {
        painter.Paint(area.And(inside));
        return 1;
    }
    for (const Area &part : {Area{area.left, area.top, area.right, hole.top}, Area{area.left, hole.top, hole.left, hole.bottom},
                             Area{hole.right, hole.top, area.right, hole.bottom}, Area{area.left, hole.bottom, area.right, area.bottom}})
        painter.Paint(part.And(inside));
    return 1;
}

struct Point
{
    int x, y;
};

std::vector<Point> LoadPoints(const Kernel &kernel, uint32_t pointer, unsigned count)
{
    std::vector<Point> points;
    const uint8_t *at = kernel.guest.At(pointer, count * 4);
    for (unsigned i = 0; at && i < count; ++i, at += 4)
        points.push_back({int16_t(Load16(at)), int16_t(Load16(at + 2))});
    return points;
}

enum PenStyle : W { SolidPen, DashedPen, DottedPen, DashDottedPen, DashDotDottedPen, NoPen, FramePen };

void DrawLine(Surface &to, const Area &inside, const std::vector<Point> &points, const Pen &pen, const DrawMode &mode)
{
    static constexpr std::array styles = {LineWalk::Solid, LineWalk::Dashed, LineWalk::Dotted, LineWalk::DashDotted, LineWalk::DashDotDotted};
    const uint8_t style = pen.style < styles.size() ? styles[pen.style] : LineWalk::Solid;
    const Rop rop = RopOfMode(mode.mix);
    const Brush ink = BrushOf(pen.color), gap = BrushOf(mode.background);
    Painter drawn(to, rop, &ink, mode), between(to, rop, &gap, mode);
    LineWalk line(style);
    for (size_t i = 1; i < points.size(); ++i)
    {
        const Point &from = points[i - 1], &end = points[i];
        if (style == LineWalk::Solid && from.y == end.y) // the same, but fast
        {
            const bool back = end.x < from.x;
            drawn.Paint(Area{back ? end.x + 1 : from.x, from.y, back ? from.x + 1 : end.x, from.y + 1}.And(inside));
            continue;
        }
        line.Start(from.x, from.y, end.x, end.y);
        while (line.Next())
            if (line.x >= inside.left && line.x < inside.right && line.y >= inside.top && line.y < inside.bottom)
            {
                if (line.drawn)
                    drawn.Row(line.x, line.y, 1, nullptr);
                else if (mode.opaque)
                    between.Row(line.x, line.y, 1, nullptr);
            }
    }
}

// Lines, and the rows of areas that GDI computed. The rest GDI does itself, when
// the driver says that it cannot.
W Output(Kernel &kernel, L device, W style, W count, L points, L pen, L brush, L mode, L clip)
{
    constexpr W ScanLines = 4, PolyLine = 18, CannotDraw = 0xffff, Done = 1;
    if (style != ScanLines && style != PolyLine)
        return CannotDraw;
    const std::vector<Point> places = LoadPoints(kernel, points, count);
    const DrawMode draw_mode = LoadDrawMode(kernel, mode);
    Pen ink;
    const uint8_t *const at = pen ? kernel.guest.At(pen, sizeof ink) : nullptr;
    if (at)
        std::memcpy(&ink, at, sizeof ink);
    const bool has_pen = at && ink.style != NoPen;
    Surface to(kernel, device);
    const Area inside = LoadArea(kernel, clip, to.All()).And(to.All());
    if (style == PolyLine)
    {
        if (has_pen)
            DrawLine(to, inside, places, ink, draw_mode);
        return Done;
    }
    std::optional<Brush> filling = LoadBrush(kernel, brush);
    if (!filling && has_pen)
        filling = BrushOf(ink.color);
    if (!filling || places.empty())
        return Done;
    // The first point has the row; the others each a start and an end in it.
    Painter painter(to, RopOfMode(draw_mode.mix), &*filling, draw_mode, !draw_mode.opaque);
    const int y = places[0].y;
    for (size_t i = 1; i < places.size(); ++i)
        painter.Paint(Area{places[i].x, y, places[i].y, y + 1}.And(inside));
    return Done;
}

// Without a mode it asks for the pixel's colour.
L Pixel(Kernel &kernel, L device, W place_x, W place_y, L color, L mode)
{
    const int x = int16_t(place_x), y = int16_t(place_y);
    Surface surface(kernel, device);
    if (Area{x, y, x + 1, y + 1}.And(surface.All()).Empty())
        return Failed;
    if (mode)
    {
        const DrawMode draw_mode = LoadDrawMode(kernel, mode);
        const Brush brush = BrushOf(color);
        Painter(surface, RopOfMode(draw_mode.mix), &brush, draw_mode).Row(x, y, 1, nullptr);
        return 0;
    }
    std::array<uint8_t, Screen::ColorBytes> pixel;
    surface.Read(x, y, 1, pixel.data());
    return surface.ColorOf(pixel.data());
}

// Looks in a row for the first pixel that has the colour, or that has another
W ScanLR(Kernel &kernel, L device, W from_x, W place_y, L color, W style)
{
    constexpr W SameColor = 1, ToTheLeft = 2, NotFound = 0xffff, Outside = 0x8000;
    const int x = int16_t(from_x), y = int16_t(place_y);
    const Surface surface(kernel, device);
    if (Area{x, y, x + 1, y + 1}.And(surface.All()).Empty())
        return Outside;
    const size_t size = surface.PixelBytes();
    std::array<uint8_t, Screen::ColorBytes> searched;
    surface.Fill(searched.data(), 1, color);
    std::vector<uint8_t> row(size_t(surface.Width()) * size);
    surface.Read(0, y, surface.Width(), row.data());
    for (int at = x; at >= 0 && at < surface.Width(); at += style & ToTheLeft ? -1 : 1)
        if (!std::memcmp(&row[size_t(at) * size], searched.data(), size) == ((style & SameColor) != 0))
            return W(at);
    return NotFound;
}

} // namespace

void AddDrawingFunctions(Exports &table)
{
    table.Add(1, "BITBLT", BitBlt);
    table.Add(8, "OUTPUT", Output);
    table.Add(9, "PIXEL", Pixel);
    table.Add(12, "SCANLR", ScanLR);
    table.Add(17, "FASTBORDER", FastBorder);
    table.Add(27, "STRETCHBLT", StretchBlt);
}

} // namespace neo3x
