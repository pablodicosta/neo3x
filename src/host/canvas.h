// SPDX-License-Identifier: GPL-2.0-or-later
// Small pictures that neo3x draws itself, with text in a font of the user's own Windows.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace neo3x
{

// A raster font as Windows 3.1 has them in its .FON files
class RasterFont
{
  public:
    RasterFont() = default;
    // The first size in the file; a font without letters if it has none
    explicit RasterFont(const std::vector<uint8_t> &file);
    bool IsEmpty() const { return !height; }
    int Height() const { return height; }
    int Width(std::string_view text) const;
    bool HasPixel(uint8_t letter, int x, int y) const;
    int Width(uint8_t letter) const { return letters[letter].width; }

  private:
    struct Letter
    {
        int width = 0;
        std::vector<uint8_t> bits; // the first 8 pixels of all rows, then the next 8
    };
    std::array<Letter, 256> letters;
    int height = 0;
};

struct Rectangle
{
    int x = 0, y = 0, width = 0, height = 0;
    bool Has(int px, int py) const { return px >= x && px < x + width && py >= y && py < y + height; }
};

class Canvas
{
  public:
    // 0xAARRGGBB, all of them opaque
    enum Color : uint32_t
    {
        Black = 0xff000000,
        White = 0xffffffff,
        Face = 0xffc0c0c0,
        Shadow = 0xff808080,
        Highlight = 0xff000080,
        Cyan = 0xff80ffff,
    };

    Canvas(int across, int down, Color color) : width(across), height(down), pixels(size_t(across) * size_t(down), color) {}
    int Width() const { return width; }
    int Height() const { return height; }
    const uint32_t *Pixels() const { return pixels.data(); }

    // What lies outside is left out.
    void Set(int x, int y, Color color);
    void Fill(const Rectangle &area, Color color);
    // A button: above and left in one colour, below and right in the other
    void Edge(const Rectangle &area, Color above, Color below);
    // Letters of Windows' own character set
    void Text(int x, int y, std::string_view text, const RasterFont &font, Color color);
    // Rows of letters: # black, w white, s and g the greys, b blue, c cyan; all others leave what is there
    void Icon(int x, int y, const std::array<const char *, 16> &rows);

  private:
    int width, height;
    std::vector<uint32_t> pixels;
};

// UTF-8 in Windows' character set; a letter that it does not have becomes a question mark.
std::string ToWindowsText(std::string_view text);
// The text, or its beginning with "..." if it is wider than that
std::string Shortened(std::string text, const RasterFont &font, int width);

} // namespace neo3x
