// SPDX-License-Identifier: GPL-2.0-or-later
#include "drivers/screen.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>
#include "drivers/raster.h"

namespace neo3x
{

void Screen::SetSize(int new_width, int new_height, Kind kind)
{
    const Drawing drawing(*this);
    width = new_width;
    height = new_height;
    pixel_bytes = kind == Kind::Palette ? 1 : ColorBytes;
    pixels.assign(size_t(width) * size_t(height) * pixel_bytes, 0);
    for (unsigned number = 0; number < PaletteSize; ++number)
        palette[number] = IsFixed(number) ? FixedColor(number) : 0;
}

void Screen::SetPointer(const Pointer &shape)
{
    const Drawing drawing(*this);
    pointer = shape;
}

void Screen::MovePointer(int x, int y)
{
    const Drawing drawing(*this);
    place = {x, y};
}

void Screen::SetTrail(int length)
{
    const Drawing drawing(*this);
    trail_length = size_t(length);
    trail.clear();
}

void Screen::MoveTrail()
{
    if (trail_length && place != place_before)
        trail.push_back(place_before);
    else if (!trail.empty())
        trail.pop_front();
    if (trail.size() > trail_length)
        trail.pop_front();
    place_before = place;
}

void Screen::Changed()
{
    ++changes;
    if (!told && notify)
    {
        told = true;
        notify();
    }
}

void Screen::Notify(std::function<void()> function)
{
    const std::lock_guard lock(mutex);
    notify = std::move(function);
    told = false;
}

bool Screen::TakePicture(std::vector<uint8_t> &picture, uint64_t &number)
{
    const std::lock_guard lock(mutex);
    told = false;
    if (number == changes)
        return false;
    number = changes;
    if (HasPalette())
    {
        picture.resize(pixels.size() * ColorBytes);
        for (size_t i = 0; i < pixels.size(); ++i)
            for (unsigned part = 0; part < ColorBytes; ++part)
                picture[i * ColorBytes + part] = uint8_t(palette[pixels[i]] >> part * 8);
    }
    else
        picture = pixels;
    MoveTrail();
    for (const Place &one : trail)
        DrawPointer(picture, one);
    DrawPointer(picture, place);
    if (!trail.empty())
        Changed(); // the next picture has one less
    return true;
}

void Screen::DrawPointer(std::vector<uint8_t> &picture, const Place &at) const
{
    for (int row = 0; row < pointer.height; ++row)
        for (int column = 0; column < pointer.width; ++column)
        {
            const int x = at.x - pointer.hot_x + column, y = at.y - pointer.hot_y + row;
            if (x < 0 || y < 0 || x >= width || y >= height)
                continue;
            const size_t bit = size_t(row) * size_t(pointer.width) + size_t(column);
            uint8_t *const pixel = &picture[(size_t(y) * size_t(width) + size_t(x)) * ColorBytes];
            for (unsigned part = 0; part < ColorBytes; ++part)
                pixel[part] = uint8_t((pixel[part] & pointer.kept[bit]) ^ pointer.inverted[bit]);
        }
}

} // namespace neo3x
