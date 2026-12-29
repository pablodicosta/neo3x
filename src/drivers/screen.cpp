// SPDX-License-Identifier: GPL-2.0-or-later
#include "drivers/screen.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>

namespace neo3x
{

void Screen::SetSize(int new_width, int new_height)
{
    const Drawing drawing(*this);
    width = new_width;
    height = new_height;
    pixels.assign(size_t(width) * size_t(height) * PixelBytes, 0);
}

void Screen::SetPointer(const Pointer &shape)
{
    const Drawing drawing(*this);
    pointer = shape;
}

void Screen::MovePointer(int x, int y)
{
    const Drawing drawing(*this);
    pointer_x = x;
    pointer_y = y;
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
    picture = pixels;
    DrawPointer(picture);
    return true;
}

void Screen::DrawPointer(std::vector<uint8_t> &picture) const
{
    for (int row = 0; row < pointer.height; ++row)
        for (int column = 0; column < pointer.width; ++column)
        {
            const int x = pointer_x - pointer.hot_x + column, y = pointer_y - pointer.hot_y + row;
            if (x < 0 || y < 0 || x >= width || y >= height)
                continue;
            const size_t bit = size_t(row) * size_t(pointer.width) + size_t(column);
            uint8_t *const pixel = &picture[(size_t(y) * size_t(width) + size_t(x)) * PixelBytes];
            for (unsigned part = 0; part < PixelBytes; ++part)
                pixel[part] = uint8_t((pixel[part] & pointer.kept[bit]) ^ pointer.inverted[bit]);
        }
}

} // namespace neo3x
