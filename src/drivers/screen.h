// SPDX-License-Identifier: GPL-2.0-or-later
// What the monitor of a PC would show: the pixels that DISPLAY draws, and the
// mouse pointer above them. The guest's thread draws; other threads look.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>

namespace neo3x
{

class Screen
{
  public:
    static constexpr int UsualWidth = 1024, UsualHeight = 768;
    static constexpr int LeastWidth = 640, LeastHeight = 480, MostWidth = 4096, MostHeight = 4096;
    static constexpr unsigned PixelBytes = 3; // blue, green, red

    // The mouse pointer: for each pixel, what stays of the screen (AND), and
    // what is then turned over (XOR); both 0 or FFh.
    struct Pointer
    {
        int hot_x = 0, hot_y = 0, width = 0, height = 0; // no width: it is hidden
        std::vector<uint8_t> kept, inverted;
    };

    Screen() { SetSize(UsualWidth, UsualHeight); }
    void SetSize(int width, int height); // before Windows starts
    int Width() const { return width; }
    int Height() const { return height; }

    // --- for the thread that draws

    // While there is one, nobody else sees the pixels. They count as changed
    // when the last one goes.
    class Drawing
    {
      public:
        explicit Drawing(Screen &owner) : screen(owner), lock(owner.mutex) {}
        ~Drawing() { screen.Changed(); }
        Drawing(const Drawing &) = delete;
        Drawing &operator=(const Drawing &) = delete;

      private:
        Screen &screen;
        std::unique_lock<std::recursive_mutex> lock;
    };
    uint8_t *Row(int y) { return &pixels[size_t(y) * size_t(width) * PixelBytes]; }
    void SetPointer(const Pointer &shape);
    void MovePointer(int x, int y);

    // --- for any thread

    // A copy of what the screen shows, pointer included, row by row from the top.
    // False, and no copy, if nothing changed since the picture with this number;
    // 0 is before all.
    bool TakePicture(std::vector<uint8_t> &picture, uint64_t &number);
    // Called after a change in the thread that draws, but only once until
    // someone takes a picture.
    void Notify(std::function<void()> function);

  private:
    void Changed();
    void DrawPointer(std::vector<uint8_t> &picture) const;

    std::recursive_mutex mutex;
    int width = 0, height = 0;
    std::vector<uint8_t> pixels;
    Pointer pointer;
    int pointer_x = 0, pointer_y = 0;
    uint64_t changes = 1;
    bool told = false;
    std::function<void()> notify;
};

} // namespace neo3x
