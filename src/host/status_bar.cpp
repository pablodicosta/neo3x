// SPDX-License-Identifier: GPL-2.0-or-later
#include "host/status_bar.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "dos/files.h"
#include "host/canvas.h"
#include "host/disks.h"

namespace neo3x
{

namespace
{

constexpr int IconSize = 16, Gap = 4, LongestName = 230, LineHeight = 18, SeparatorHeight = 7, MarkWidth = 18;

constexpr std::array<const char *, IconSize> Floppy = {
    "................", ".#############..", ".#b#wwwwgg#bb#..", ".#b#wwwwgg#bbb#.", ".#b#wwwwgg#bbb#.", ".#b#wwwwwwwbbb#.",
    ".#bb#######bbb#.", ".#bbbbbbbbbbbb#.", ".#b##########b#.", ".#b#wwwwwwww#b#.", ".#b#wggggggw#b#.", ".#b#wwwwwwww#b#.",
    ".#b#wggggggw#b#.", ".#b#wwwwwwww#b#.", ".##############.", "................"};
constexpr std::array<const char *, IconSize> Cd = {
    ".......##.......", "....###cc###....", "...#sssccccw#...", "..#ssssccccww#..", ".#ssssscccwwww#.", ".#sssssscwwwww#.",
    ".#ssss####wwss#.", "#sssss#..#sssss#", "#sssss#..#sssss#", ".#ssww####ssss#.", ".#wwwwwcssssss#.", ".#wwwwcccsssss#.",
    "..#wwccccssss#..", "...#wccccsss#...", "....###cc###....", ".......##......."};

} // namespace

StatusBar::StatusBar(std::shared_ptr<Disks> own, RasterFont letters, int across, int below)
    : disks(std::move(own)), font(std::move(letters)), width(across), top(below)
{
    Update();
}

void StatusBar::Update()
{
    drives = disks->Drives();
    buttons.clear();
    int x = Gap;
    for (const Disks::Drive &drive : drives)
    {
        const std::string in_it = drive.InIt();
        Button button;
        button.text = std::string(1, drive.letter) + ": " + (in_it.empty() ? "empty" : Shortened(ToWindowsText(in_it), font, LongestName));
        button.place = {x, top + 2, Gap + IconSize + Gap + font.Width(button.text) + Gap, Height - 3};
        x += button.place.width + Gap;
        buttons.push_back(std::move(button));
    }
    if (IsOpen())
        OpenList(open);
}

void StatusBar::OpenList(int number)
{
    open = number;
    pointed_line = -1;
    lines.clear();
    const Disks::Drive drive = drives[size_t(number)];
    const bool is_floppy = drive.kind == Files::Kind::Floppy;
    const auto add = [&](const std::string &text, std::function<void()> action, bool marked = false) { lines.push_back({text, std::move(action), marked}); };
    // Those around the current one, if there is no room for all
    const auto room = size_t(std::max((top - 2 * Gap - 4 * LineHeight - 2 * SeparatorHeight) / LineHeight, 1));
    const size_t first = drive.names.size() <= room ? 0 : std::min(drive.current - std::min(drive.current, room / 2), drive.names.size() - room);
    for (size_t i = first; i < std::min(drive.names.size(), first + room); ++i)
        add(Shortened(ToWindowsText(drive.names[i]), font, 2 * LongestName), [this, drive, i] { disks->PutIn(drive.letter, i); }, drive.is_in && i == drive.current);
    if (!drive.names.empty())
        add("", {});
    add(is_floppy ? "Choose images of floppies..." : "Choose the image of a CD...", [this, drive] { on_choose(drive.kind, false); });
    add(is_floppy ? "Choose a folder as a floppy..." : "Choose a folder as a CD...", [this, drive] { on_choose(drive.kind, true); });
    if (drive.is_in)
    {
        add("", {});
        add("Take it out", [this, drive] { disks->Eject(drive.letter); });
    }
    list_place = {buttons[size_t(number)].place.x, 0, 0, 2};
    for (const Line &line : lines)
    {
        list_place.width = std::max(list_place.width, MarkWidth + font.Width(line.text) + 3 * Gap);
        list_place.height += line.text.empty() ? SeparatorHeight : LineHeight;
    }
    list_place.x = std::max(std::min(list_place.x, width - list_place.width), 0);
    list_place.y = top - list_place.height;
}

bool StatusBar::Covers(int x, int y) const { return y >= top || (IsOpen() && list_place.Has(x, y)); }

int StatusBar::LineAt(int x, int y) const
{
    if (!IsOpen() || !list_place.Has(x, y))
        return -1;
    int below = list_place.y + 1;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        below += lines[i].text.empty() ? SeparatorHeight : LineHeight;
        if (y < below)
            return lines[i].text.empty() ? -1 : int(i);
    }
    return -1;
}

bool StatusBar::Click(int x, int y)
{
    if (!Covers(x, y))
    {
        const bool was_open = IsOpen();
        Close();
        return was_open;
    }
    if (const int line = LineAt(x, y); line >= 0)
    {
        const std::function<void()> action = lines[size_t(line)].action; // it may change the lines
        Close();
        action();
        return true;
    }
    if (y < top)
        return true;
    const int before = std::exchange(open, -1);
    for (size_t i = 0; i < buttons.size(); ++i)
        if (buttons[i].place.Has(x, y) && before != int(i))
            OpenList(int(i));
    return true;
}

bool StatusBar::Point(int x, int y)
{
    int button = -1;
    for (size_t i = 0; i < buttons.size(); ++i)
        if (buttons[i].place.Has(x, y))
            button = int(i);
    const int line = LineAt(x, y);
    const bool other_button = std::exchange(pointed_button, button) != button;
    return std::exchange(pointed_line, line) != line || other_button;
}

Canvas StatusBar::Draw() const
{
    Canvas canvas(width, Height, Canvas::Face);
    canvas.Fill({0, 0, width, 1}, Canvas::Black);
    canvas.Fill({0, 1, width, 1}, Canvas::White);
    for (size_t i = 0; i < buttons.size(); ++i)
    {
        Rectangle place = buttons[i].place;
        place.y -= top;
        const bool is_down = open == int(i);
        if (is_down)
            canvas.Edge(place, Canvas::Shadow, Canvas::White);
        else if (pointed_button == int(i))
            canvas.Edge(place, Canvas::White, Canvas::Shadow);
        const int x = place.x + Gap + is_down, y = place.y + is_down;
        canvas.Icon(x, y + (place.height - IconSize) / 2, drives[i].kind == Files::Kind::Floppy ? Floppy : Cd);
        canvas.Text(x + IconSize + Gap, y + (place.height - font.Height()) / 2, buttons[i].text, font, drives[i].is_in ? Canvas::Black : Canvas::Shadow);
    }
    return canvas;
}

Canvas StatusBar::DrawList() const
{
    Canvas canvas(list_place.width, list_place.height, Canvas::White);
    canvas.Edge({0, 0, list_place.width, list_place.height}, Canvas::Black, Canvas::Black);
    int y = 1;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        const Line &line = lines[i];
        if (line.text.empty())
        {
            canvas.Fill({1, y + SeparatorHeight / 2, list_place.width - 2, 1}, Canvas::Black);
            y += SeparatorHeight;
            continue;
        }
        const bool pointed = pointed_line == int(i);
        const Canvas::Color color = pointed ? Canvas::White : Canvas::Black;
        if (pointed)
            canvas.Fill({1, y, list_place.width - 2, LineHeight}, Canvas::Highlight);
        for (int step = 0; line.marked && step < 7; ++step) // a tick: down to the right, then up
            canvas.Fill({5 + step, y + (step < 3 ? 8 + step : 12 - step), 1, 3}, color);
        canvas.Text(MarkWidth, y + (LineHeight - font.Height()) / 2, line.text, font, color);
        y += LineHeight;
    }
    return canvas;
}

} // namespace neo3x
