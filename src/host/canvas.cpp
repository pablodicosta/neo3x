// SPDX-License-Identifier: GPL-2.0-or-later
#include "host/canvas.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include "cpu/bytes.h"

namespace neo3x
{

namespace
{

// Where the first font is in a file with several sizes: a resource of an NE file, as
// Microsoft described both. 0 if there is none.
size_t FindFont(const std::vector<uint8_t> &file)
{
    constexpr size_t NewHeader = 0x3c, Resources = 0x24;
    constexpr unsigned FontType = 0x8008, TypeSize = 8, ResourceSize = 12;
    const auto word = [&](size_t at) { return at + 2 <= file.size() ? unsigned(Load16(&file[at])) : 0U; };
    if (file.size() < NewHeader + 4)
        return 0;
    const size_t header = Load32(&file[NewHeader]), table = header + word(header + Resources);
    for (size_t type = table + 2; word(type); type += TypeSize + size_t(word(type + 2)) * ResourceSize)
        if (word(type) == FontType && word(type + 2))
            return size_t(word(type + TypeSize)) << (word(table) & 15);
    return 0;
}

} // namespace

RasterFont::RasterFont(const std::vector<uint8_t> &file)
{
    constexpr size_t Type = 66, PixelHeight = 88, First = 95, Last = 96, HeaderSize = 118, TableOfVersion3 = 148;
    constexpr unsigned Version3 = 0x300, IsVector = 1, MostHeight = 64, MostWidth = 128;
    const size_t start = FindFont(file);
    if (!start || start + TableOfVersion3 > file.size() || Load16(&file[start + Type]) & IsVector)
        return;
    const bool is_new = Load16(&file[start]) == Version3;
    const size_t table = start + (is_new ? TableOfVersion3 : HeaderSize), entry_size = is_new ? 6 : 4;
    const unsigned rows = Load16(&file[start + PixelHeight]);
    if (!rows || rows > MostHeight)
        return;
    for (unsigned letter = file[start + First]; letter <= file[start + Last]; ++letter)
    {
        const size_t entry = table + (letter - file[start + First]) * entry_size;
        if (entry + entry_size > file.size())
            return;
        const unsigned width = Load16(&file[entry]);
        const size_t bits = start + (is_new ? Load32(&file[entry + 2]) : Load16(&file[entry + 2])), size = size_t((width + 7) / 8) * rows;
        if (width > MostWidth || bits + size > file.size())
            return;
        letters[letter].width = int(width);
        letters[letter].bits.assign(file.begin() + ptrdiff_t(bits), file.begin() + ptrdiff_t(bits + size));
    }
    height = int(rows);
}

int RasterFont::Width(std::string_view text) const
{
    int width = 0;
    for (const char letter : text)
        width += Width(uint8_t(letter));
    return width;
}

bool RasterFont::HasPixel(uint8_t letter, int x, int y) const { return letters[letter].bits[size_t(x) / 8 * size_t(height) + size_t(y)] >> (7 - x % 8) & 1; }

void Canvas::Set(int x, int y, Color color)
{
    if (x >= 0 && x < width && y >= 0 && y < height)
        pixels[size_t(y) * size_t(width) + size_t(x)] = color;
}

void Canvas::Fill(const Rectangle &area, Color color)
{
    for (int y = area.y; y < area.y + area.height; ++y)
        for (int x = area.x; x < area.x + area.width; ++x)
            Set(x, y, color);
}

void Canvas::Edge(const Rectangle &area, Color above, Color below)
{
    Fill({area.x, area.y, area.width, 1}, above);
    Fill({area.x, area.y, 1, area.height}, above);
    Fill({area.x, area.y + area.height - 1, area.width, 1}, below);
    Fill({area.x + area.width - 1, area.y, 1, area.height}, below);
}

void Canvas::Text(int x, int y, std::string_view text, const RasterFont &font, Color color)
{
    for (const char one : text)
    {
        const auto letter = uint8_t(one);
        for (int row = 0; row < font.Height(); ++row)
            for (int column = 0; column < font.Width(letter); ++column)
                if (font.HasPixel(letter, column, row))
                    Set(x + column, y + row, color);
        x += font.Width(letter);
    }
}

void Canvas::Icon(int x, int y, const std::array<const char *, 16> &rows)
{
    static constexpr struct
    {
        char letter;
        Color color;
    } colors[] = {{'#', Black}, {'w', White}, {'s', Face}, {'g', Shadow}, {'b', Highlight}, {'c', Cyan}};
    for (const char *row : rows)
    {
        for (int column = 0; row[column]; ++column)
            for (const auto &[letter, color] : colors)
                if (row[column] == letter)
                    Set(x + column, y, color);
        ++y;
    }
}

std::string ToWindowsText(std::string_view text)
{
    std::string result;
    for (size_t i = 0; i < text.size();)
    {
        const auto first = uint8_t(text[i++]);
        unsigned code = first;
        const int more = first >= 0xf0 ? 3 : first >= 0xe0 ? 2 : first >= 0xc0 ? 1 : 0;
        if (more)
            code = first & (0x3f >> more);
        for (int left = more; left && i < text.size() && (uint8_t(text[i]) & 0xc0) == 0x80; --left)
            code = code << 6 | (uint8_t(text[i++]) & 0x3f);
        const bool is_there = more ? code >= 0xa0 && code <= 0xff : code >= ' ' && code < 0x7f;
        result += is_there ? char(code) : '?';
    }
    return result;
}

std::string Shortened(std::string text, const RasterFont &font, int width)
{
    constexpr std::string_view More = "...";
    if (font.Width(text) <= width)
        return text;
    while (!text.empty() && font.Width(text) + font.Width(More) > width)
        text.pop_back();
    return text.append(More);
}

} // namespace neo3x
