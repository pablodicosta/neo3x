// SPDX-License-Identifier: GPL-2.0-or-later
// What the monitor of a PC would show: the pixels that DISPLAY draws, and the
// mouse pointer above them. The guest's thread draws; other threads look.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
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
    // Two kinds: a pixel is a colour itself, or the number of one in a palette.
    enum class Kind { Colors, Palette };
    static constexpr unsigned ColorBytes = 3; // blue, green, red
    static constexpr unsigned PaletteSize = 256;

    // The mouse pointer: for each pixel, what stays of the screen (AND), and
    // what is then turned over (XOR); both 0 or FFh.
    struct Pointer
    {
        int hot_x = 0, hot_y = 0, width = 0, height = 0; // no width: it is hidden
        std::vector<uint8_t> kept, inverted;
    };

    Screen() { SetSize(UsualWidth, UsualHeight); }
    // Before Windows starts
    void SetSize(int width, int height, Kind kind = Kind::Colors);
    bool HasPalette() const { return pixel_bytes == 1; }
    unsigned PixelBytes() const { return pixel_bytes; }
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
    uint8_t *Row(int y) { return &pixels[size_t(y) * size_t(width) * pixel_bytes]; }
    // 0x00RRGGBB
    void SetPaletteColor(unsigned number, uint32_t color) { palette[number] = color; }
    uint32_t PaletteColor(unsigned number) const { return palette[number]; }
    void SetPointer(const Pointer &shape);
    void MovePointer(int x, int y);
    // So many copies of the pointer follow it, where it was in the pictures
    // before; when it rests, they go one by one.
    void SetTrail(int length);

    // --- for any thread

    // A copy of what the screen shows, pointer included, row by row from the top,
    // with ColorBytes for each pixel.
    // False, and no copy, if nothing changed since the picture with this number;
    // 0 is before all.
    bool TakePicture(std::vector<uint8_t> &picture, uint64_t &number);
    // Called after a change in the thread that draws, but only once until
    // someone takes a picture.
    void Notify(std::function<void()> function);

  private:
    void Changed();
    struct Place
    {
        int x = 0, y = 0;
        bool operator==(const Place &) const = default;
    };
    void MoveTrail();
    void DrawPointer(std::vector<uint8_t> &picture, const Place &place) const;

    std::recursive_mutex mutex;
    int width = 0, height = 0;
    unsigned pixel_bytes = ColorBytes;
    std::vector<uint8_t> pixels;
    std::array<uint32_t, PaletteSize> palette = {};
    Pointer pointer;
    Place place, place_before; // of the pointer now, and in the last picture
    size_t trail_length = 0;
    std::deque<Place> trail; // the oldest first
    uint64_t changes = 1;
    bool told = false;
    std::function<void()> notify;
};

} // namespace neo3x
