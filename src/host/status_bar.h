// SPDX-License-Identifier: GPL-2.0-or-later
// The bar below Windows' screen: the drives with the disks that are in them. A click on
// one opens a list, to change the disk, choose others, or take it out.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "dos/files.h"
#include "host/canvas.h"
#include "host/disks.h"

namespace neo3x
{

// Places are those of the picture with the bar at its lower end.
class StatusBar
{
  public:
    static constexpr int Height = 24;

    // `below`: where the bar begins, which is the height of Windows' screen
    StatusBar(std::shared_ptr<Disks> own, RasterFont letters, int across, int below);

    // The user wants to choose the images of disks, or a folder.
    std::function<void(Files::Kind kind, bool folder)> on_choose = [](Files::Kind, bool) {};

    bool IsOpen() const { return open >= 0; } // the list of a drive
    void Close() { open = -1; }
    // Whether this place belongs to the bar or the list, and not to Windows
    bool Covers(int x, int y) const;
    // The mouse's button went down. False if that was for Windows; an open list closes in any case.
    bool Click(int x, int y);
    // The mouse is here now. True if something looks different
    bool Point(int x, int y);
    // The disks have changed.
    void Update();

    Canvas Draw() const;
    // Of the list that is open
    const Rectangle &ListPlace() const { return list_place; }
    Canvas DrawList() const;

  private:
    struct Button
    {
        Rectangle place;
        std::string text;
    };
    struct Line
    {
        std::string text; // none: a line between two parts
        std::function<void()> action;
        bool marked = false;
    };
    void OpenList(int drive);
    int LineAt(int x, int y) const;

    const std::shared_ptr<Disks> disks;
    const RasterFont font;
    const int width, top;
    std::vector<Disks::Drive> drives;
    std::vector<Button> buttons; // one for each drive
    int open = -1;               // the drive whose list is shown
    std::vector<Line> lines;
    Rectangle list_place;
    int pointed_button = -1, pointed_line = -1;
};

} // namespace neo3x
