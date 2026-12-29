// SPDX-License-Identifier: GPL-2.0-or-later
#include "drivers/raster.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iterator>

namespace neo3x
{

Rop RopOfMode(unsigned mode)
{
    const unsigned results = (mode - 1) & 15; // for pattern (2) and destination (1)
    const unsigned without = results & 3, with = results >> 2;
    return Rop((with | with << 2) << 4 | without | without << 2);
}

namespace
{

// Bit by bit: `one` where the selection is set, else `zero`
constexpr unsigned Select(unsigned selection, unsigned one, unsigned zero) { return zero ^ ((one ^ zero) & selection); }

} // namespace

void Combine(Rop rop, const uint8_t *pattern, const uint8_t *source, uint8_t *destination, size_t count)
{
    if (rop == CopyPattern || rop == CopySource)
    {
        std::copy_n(rop == CopyPattern ? pattern : source, count, destination);
        return;
    }
    std::array<unsigned, 8> result;
    for (unsigned i = 0; i < result.size(); ++i)
        result[i] = rop >> i & 1 ? 0xff : 0;
    const uint8_t *const p = UsesPattern(rop) ? pattern : destination;
    const uint8_t *const s = UsesSource(rop) ? source : destination;
    for (size_t i = 0; i < count; ++i)
    {
        const unsigned d = destination[i];
        destination[i] = uint8_t(Select(p[i], Select(s[i], Select(d, result[7], result[6]), Select(d, result[5], result[4])),
                                        Select(s[i], Select(d, result[3], result[2]), Select(d, result[1], result[0]))));
    }
}

const std::array<uint32_t, 16> VgaColors = {0x000000, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080, 0x008080, 0x808080,
                                            0xc0c0c0, 0xff0000, 0x00ff00, 0xffff00, 0x0000ff, 0xff00ff, 0x00ffff, 0xffffff};

unsigned NearestVgaColor(uint32_t color)
{
    constexpr unsigned Black = 0, DarkGrey = 7, LightGrey = 8, White = 15, Bright = 8;
    const int parts[] = {int(color >> 16 & 255), int(color >> 8 & 255), int(color & 255)}; // red, green, blue
    const int largest = std::max({parts[0], parts[1], parts[2]}), smallest = std::min({parts[0], parts[1], parts[2]});
    const int middle = parts[0] + parts[1] + parts[2] - largest - smallest;
    if (largest <= 64)
        return Black;
    if (smallest + middle > largest && 2 * smallest >= middle)
        return largest <= 160 ? DarkGrey : largest <= 223 ? LightGrey : White;
    unsigned number = largest >= 192 ? Bright : 0;
    for (unsigned i = 0; i < 3; ++i)
        if (parts[i] == largest || (parts[i] == middle && 2 * middle > largest + smallest))
            number |= 1 << i;
    return number;
}

namespace
{

constexpr unsigned FirstOfCube = 16, CubeSide = 6, CubeStep = 51, FirstGrey = FirstOfCube + CubeSide * CubeSide * CubeSide,
                   Greys = 256 - FirstGrey, DarkestGrey = 8, GreyStep = 10;

} // namespace

uint32_t TableColor(unsigned number)
{
    if (number < FirstOfCube)
        return VgaColors[number];
    if (number >= FirstGrey)
        return (DarkestGrey + (number - FirstGrey) * GreyStep) * 0x010101;
    number -= FirstOfCube;
    return (number / (CubeSide * CubeSide) << 16 | number / CubeSide % CubeSide << 8 | number % CubeSide) * CubeStep;
}

unsigned NearestTableColor(uint32_t color)
{
    const unsigned red = color >> 16 & 255, green = color >> 8 & 255, blue = color & 255;
    const auto step = [](unsigned part) { return (part + CubeStep / 2) / CubeStep; };
    const unsigned light = (red + green + blue) / 3;
    const unsigned candidates[] = {NearestVgaColor(color), FirstOfCube + (step(red) * CubeSide + step(green)) * CubeSide + step(blue),
                                   FirstGrey + std::min((std::max(light, DarkestGrey) - DarkestGrey + GreyStep / 2) / GreyStep, Greys - 1)};
    const auto distance = [&](unsigned number) {
        const uint32_t other = TableColor(number);
        const auto square = [](unsigned a, unsigned b) { return a > b ? (a - b) * (a - b) : (b - a) * (b - a); };
        return square(red, other >> 16 & 255) + square(green, other >> 8 & 255) + square(blue, other & 255);
    };
    return *std::min_element(std::begin(candidates), std::end(candidates), [&](unsigned a, unsigned b) { return distance(a) < distance(b); });
}

bool IsNearWhite(uint32_t color)
{
    // The light ones of the 16: the greys but the dark one, green, and all of two parts
    constexpr unsigned light = 1 << 8 | 1 << 10 | 1 << 11 | 1 << 13 | 1 << 14 | 1 << 15;
    return light >> NearestVgaColor(color) & 1;
}

std::array<uint8_t, 8> Dither(uint32_t color)
{
    // The order in which the pixels of a square become white (Bayer)
    static constexpr auto order = [] {
        std::array<std::array<unsigned, 8>, 8> places = {};
        for (unsigned size = 1; size < 8; size *= 2)
            for (unsigned y = 0; y < size; ++y)
                for (unsigned x = 0; x < size; ++x)
                {
                    const unsigned place = places[y][x] * 4;
                    places[y][x] = place;
                    places[y + size][x + size] = place + 1;
                    places[y][x + size] = place + 2;
                    places[y + size][x] = place + 3;
                }
        return places;
    }();
    const unsigned level = ((color >> 16 & 255) + 2 * (color >> 8 & 255) + (color & 255) + 4) / 16; // 0 to 64
    if (level == 16)
        return {0x88, 0x22, 0x88, 0x22, 0x88, 0x22, 0x88, 0x22};
    if (level == 48)
        return {0xdd, 0x77, 0xdd, 0x77, 0xdd, 0x77, 0xdd, 0x77};
    std::array<uint8_t, 8> lines = {};
    for (unsigned y = 0; y < 8; ++y)
        for (unsigned x = 0; x < 8; ++x)
            if (order[y][x] < level)
                lines[y] = uint8_t(lines[y] | 0x80 >> x);
    return lines;
}

void LineWalk::Start(int from_x, int from_y, int to_x, int to_y)
{
    const int width = std::abs(to_x - from_x), height = std::abs(to_y - from_y);
    long_length = left = std::max(width, height);
    short_length = std::min(width, height);
    if (!left)
        return;
    const int step_x = to_x < from_x ? -1 : 1, step_y = to_y < from_y ? -1 : 1;
    along_x = width > height;
    x = from_x;
    y = from_y;
    long_step = along_x ? step_x : step_y;
    short_step = along_x ? step_y : step_x;
    rest = 0;
    base = along_x ? from_y : from_x;
    // Half a pixel goes to the side of the line's upper end.
    half_goes_on = to_y < from_y;
}

bool LineWalk::Next()
{
    if (!left)
        return false;
    if (left != long_length)
    {
        (along_x ? x : y) += long_step;
        rest += short_length;
        if (rest >= long_length)
        {
            rest -= long_length;
            base += short_step;
        }
    }
    --left;
    const bool further = 2 * rest > long_length || (2 * rest == long_length && half_goes_on);
    (along_x ? y : x) = further ? base + short_step : base;
    drawn = style >> (7 - progress / PartUnits % 8) & 1;
    progress += along_x ? UnitsAlongX : UnitsAlongY;
    return true;
}

} // namespace neo3x
