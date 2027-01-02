// SPDX-License-Identifier: GPL-2.0-or-later
// The window without a monitor: SDL's "dummy" display. What a user does with
// it has to arrive in the queue that the keyboard and mouse drivers read.
#include <SDL.h>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <stdlib.h>
#include <string>
#include <thread>
#include <vector>
#include "check.h"
#include "dos/disk.h"
#include "dos/files.h"
#include "drivers/input.h"
#include "drivers/screen.h"
#include "host/canvas.h"
#include "host/disks.h"
#include "host/window.h"

using namespace neo3x;

namespace
{

// The joysticks of the PC that the test runs on have no part in it.
int WithoutRealJoysticks(void *, SDL_Event *event)
{
    return event->type != SDL_JOYDEVICEADDED || SDL_JoystickIsVirtual(event->jdevice.which);
}

struct Session
{
    std::shared_ptr<Screen> screen = std::make_shared<Screen>();
    std::shared_ptr<InputQueue> input = std::make_shared<InputQueue>();
    std::shared_ptr<Disks> disks = std::make_shared<Disks>();
    bool closed = false;
    std::string error;

    bool Run(const std::function<void()> &work, const char *display = "dummy")
    {
        setenv("SDL_VIDEODRIVER", display, 1);
        screen->SetSize(Screen::LeastWidth, Screen::LeastHeight);
        SDL_SetEventFilter(WithoutRealJoysticks, nullptr);
        return RunInWindow(screen, input, disks, RasterFont(), work, closed, error);
    }

    // The next event for the drivers
    InputEvent Next()
    {
        InputEvent event;
        const auto end = InputQueue::Clock::now() + std::chrono::seconds(10);
        while (!input->Take(event))
        {
            CHECK(InputQueue::Clock::now() < end);
            input->WaitUntil(end);
        }
        return event;
    }
};

void Press(SDL_Scancode key, bool down)
{
    SDL_Event event = {};
    event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.key.keysym.scancode = key;
    SDL_PushEvent(&event);
}

void PressButton(uint8_t button, bool down, int x, int y)
{
    SDL_Event event = {};
    event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.button.button = button;
    event.button.x = x;
    event.button.y = y;
    SDL_PushEvent(&event);
}

void KeysArriveAsScanCodes()
{
    constexpr uint16_t E = InputEvent::Extended;
    // By their place on the keyboard: the codes of set 1, from the PC's documentation
    static constexpr struct
    {
        SDL_Scancode key;
        uint16_t code;
    } keys[] = {{SDL_SCANCODE_A, 0x1e},         {SDL_SCANCODE_M, 0x32},        {SDL_SCANCODE_Z, 0x2c},
                {SDL_SCANCODE_1, 0x02},         {SDL_SCANCODE_0, 0x0b},        {SDL_SCANCODE_RETURN, 0x1c},
                {SDL_SCANCODE_ESCAPE, 0x01},    {SDL_SCANCODE_SPACE, 0x39},    {SDL_SCANCODE_SLASH, 0x35},
                {SDL_SCANCODE_CAPSLOCK, 0x3a},  {SDL_SCANCODE_F1, 0x3b},       {SDL_SCANCODE_F10, 0x44},
                {SDL_SCANCODE_F11, 0x57},       {SDL_SCANCODE_F12, 0x58},      {SDL_SCANCODE_INSERT, E | 0x52},
                {SDL_SCANCODE_DELETE, E | 0x53}, {SDL_SCANCODE_HOME, E | 0x47}, {SDL_SCANCODE_PAGEDOWN, E | 0x51},
                {SDL_SCANCODE_UP, E | 0x48},    {SDL_SCANCODE_DOWN, E | 0x50}, {SDL_SCANCODE_LEFT, E | 0x4b},
                {SDL_SCANCODE_RIGHT, E | 0x4d}, {SDL_SCANCODE_KP_1, 0x4f},     {SDL_SCANCODE_KP_7, 0x47},
                {SDL_SCANCODE_KP_0, 0x52},      {SDL_SCANCODE_KP_ENTER, E | 0x1c}, {SDL_SCANCODE_KP_DIVIDE, E | 0x35},
                {SDL_SCANCODE_NONUSBACKSLASH, 0x56}, {SDL_SCANCODE_LCTRL, 0x1d}, {SDL_SCANCODE_RCTRL, E | 0x1d},
                {SDL_SCANCODE_LSHIFT, 0x2a},    {SDL_SCANCODE_RSHIFT, 0x36},   {SDL_SCANCODE_LALT, 0x38},
                {SDL_SCANCODE_RALT, E | 0x38}};
    Session session;
    CHECK(session.Run([&] {
        for (const auto &[key, code] : keys)
        {
            Press(key, true);
            Press(key, false);
            EQUAL(session.Next().code, code);
            EQUAL(session.Next().code, code | InputEvent::Released);
        }
        Press(SDL_SCANCODE_AUDIOPLAY, true); // no such key on a PC of that time
        Press(SDL_SCANCODE_B, true);
        EQUAL(session.Next().code, 0x30);
    }));
    CHECK(!session.closed);
}

// Folders as disks, one file in each. They are used in the order of their names, 9 before 10.
struct SomeDisks
{
    std::filesystem::path folder = MakeFolder();
    std::vector<std::filesystem::path> paths;
    SomeDisks()
    {
        for (const char *const name : {"disk 9", "disk 10", "disk 11"})
        {
            paths.push_back(folder / name);
            std::filesystem::create_directory(paths.back());
        }
    }
    ~SomeDisks() { std::filesystem::remove_all(folder); }
    SomeDisks(const SomeDisks &) = delete;
    SomeDisks &operator=(const SomeDisks &) = delete;
    static std::filesystem::path MakeFolder()
    {
        std::string name = (std::filesystem::temp_directory_path() / "neo3x-disks-XXXXXX").string();
        CHECK(mkdtemp(name.data()));
        return name;
    }
};

void WaitForTitle(const Disks &disks, const std::string &title)
{
    for (int i = 0; disks.Title() != title; ++i)
    {
        CHECK_MESSAGE(i < 500, "the disks are \"" + disks.Title() + "\", not \"" + title + "\"");
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

void ClicksOnTheBarAreNotForWindows()
{
    const SomeDisks some;
    Session session;
    std::string error;
    Files files(some.folder);
    session.disks->ConnectTo(files);
    CHECK(session.disks->Add(Files::Kind::Floppy, some.paths, error));
    CHECK(session.Run([&] {
        constexpr int OnBar = Screen::LeastHeight + 10;
        const auto expect = [&](InputEvent::Kind kind, int x, int y, int code) {
            const InputEvent event = session.Next();
            EQUAL(event.kind, kind);
            EQUAL(event.x, x);
            EQUAL(event.y, y);
            EQUAL(event.code, code);
        };
        PressButton(SDL_BUTTON_LEFT, true, 10, OnBar); // opens the list
        PressButton(SDL_BUTTON_LEFT, false, 10, OnBar);
        PressButton(SDL_BUTTON_LEFT, true, 20, Screen::LeastHeight - 10); // its last line: take it out
        PressButton(SDL_BUTTON_LEFT, false, 20, Screen::LeastHeight - 10);
        WaitForTitle(*session.disks, "");
        PressButton(SDL_BUTTON_RIGHT, true, 300, OnBar);
        PressButton(SDL_BUTTON_RIGHT, false, 300, OnBar);
        // What begins in Windows ends there, also when the pointer is over the bar meanwhile.
        PressButton(SDL_BUTTON_LEFT, true, 100, 50);
        expect(InputEvent::Place, 100, 50, 0);
        expect(InputEvent::Buttons, 0, 0, InputEvent::Left);
        PressButton(SDL_BUTTON_LEFT, false, 100, OnBar);
        expect(InputEvent::Place, 100, Screen::LeastHeight - 1, 0);
        expect(InputEvent::Buttons, 0, 0, 0);
        // Esc closes the list; without one it is for Windows.
        PressButton(SDL_BUTTON_LEFT, true, 10, OnBar);
        PressButton(SDL_BUTTON_LEFT, false, 10, OnBar);
        Press(SDL_SCANCODE_ESCAPE, true);
        Press(SDL_SCANCODE_ESCAPE, false);
        Press(SDL_SCANCODE_ESCAPE, true);
        EQUAL(session.Next().code, 0x01);
    }));
}

// SDL's last event of a drop has no file, but leftover bytes in its place, which nobody may free.
void TheEndOfADropHasNoFile()
{
    Session session;
    CHECK(session.Run([&] {
        SDL_Event event = {};
        event.type = SDL_DROPCOMPLETE;
        event.drop.file = reinterpret_cast<char *>(uintptr_t(0x44737e8000000004)); // NOLINT(performance-no-int-to-ptr)
        SDL_PushEvent(&event);
        Press(SDL_SCANCODE_A, true);
        EQUAL(session.Next().code, 0x1e); // it still runs
    }));
}

void WhatIsDroppedIsInTheDrive()
{
    const SomeDisks some;
    std::string error;
    Session session;
    Files files(some.folder);
    session.disks->ConnectTo(files);
    CHECK(session.Run([&] {
        CHECK(session.disks->Replace({some.paths[1], some.paths[0]}, error));
        EQUAL(session.disks->Title(), "A: disk 9 (1 of 2)"); // by their names, not as they came
        std::shared_ptr<Disk> disk;
        EQUAL(files.DiskIn(0, disk), NoError);
        EQUAL(disk->Label(), "DISK 9");
        CHECK(session.disks->Eject('A'));
        EQUAL(files.DiskIn(0, disk), NotReady);
        EQUAL(session.disks->Title(), "");
        CHECK(!session.disks->Eject('C'));
        session.disks->PutInNext(); // puts in again what was there
        EQUAL(session.disks->Title(), "A: disk 9 (1 of 2)");
        CHECK(!session.disks->Replace({some.paths[2], some.folder / "nothere.iso"}, error)); // all or none
        EQUAL(session.disks->Title(), "A: disk 9 (1 of 2)");
        CHECK(session.disks->Replace({some.folder}, error)); // it has no images, so it is a disk itself
        EQUAL(files.DiskIn(0, disk), NoError);
        CHECK(!session.disks->Title().empty());
    }));
}

// Another window gets the key's release then: Windows must not think that Alt is still down.
// The window asks the desktop for its shortcuts while Alt or Ctrl is down, and only then.
bool BecomesAskedForShortcuts(bool wanted)
{
    const auto asks = [] {
        for (uint32_t id = 1; id < 100; ++id) // each window of this process has another one
            if (SDL_Window *const window = SDL_GetWindowFromID(id))
                return (SDL_GetWindowFlags(window) & SDL_WINDOW_KEYBOARD_GRABBED) != 0;
        return false;
    };
    for (int i = 0; i < 400 && asks() != wanted; ++i) // it does so after Windows has the key
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return asks() == wanted;
}

void ShortcutsAreForWindows()
{
    Session session;
    CHECK(session.Run([&] {
        const auto press = [&](SDL_Scancode key, bool down) {
            Press(key, down);
            return session.Next().code;
        };
        press(SDL_SCANCODE_A, true);
        press(SDL_SCANCODE_A, false);
        CHECK(BecomesAskedForShortcuts(false));
        press(SDL_SCANCODE_LALT, true);
        CHECK(BecomesAskedForShortcuts(true));
        EQUAL(press(SDL_SCANCODE_TAB, true), 0x0f);
        press(SDL_SCANCODE_TAB, false);
        press(SDL_SCANCODE_RCTRL, true);
        press(SDL_SCANCODE_LALT, false);
        CHECK(BecomesAskedForShortcuts(true)); // Ctrl is still down
        press(SDL_SCANCODE_RCTRL, false);
        CHECK(BecomesAskedForShortcuts(false));
        press(SDL_SCANCODE_LCTRL, true);
        CHECK(BecomesAskedForShortcuts(true));
        SDL_Event event = {};
        event.type = SDL_WINDOWEVENT;
        event.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
        SDL_PushEvent(&event);
        CHECK(BecomesAskedForShortcuts(false));
    }));
}

void KeysAreReleasedWhenTheWindowLosesTheFocus()
{
    Session session;
    CHECK(session.Run([&] {
        Press(SDL_SCANCODE_LALT, true);
        EQUAL(session.Next().code, 0x38);
        SDL_Event event = {};
        event.type = SDL_WINDOWEVENT;
        event.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
        SDL_PushEvent(&event);
        EQUAL(session.Next().code, 0x38 | InputEvent::Released);
        Press(SDL_SCANCODE_LALT, false); // no second release
        Press(SDL_SCANCODE_C, true);
        EQUAL(session.Next().code, 0x2e);
    }));
}

void TheMouseArrivesAsPlacesAndButtons()
{
    Session session;
    CHECK(session.Run([&] {
        const auto expect = [&](InputEvent::Kind kind, int x, int y, int code) {
            const InputEvent event = session.Next();
            EQUAL(event.kind, kind);
            EQUAL(event.x, x);
            EQUAL(event.y, y);
            EQUAL(event.code, code);
        };
        PressButton(SDL_BUTTON_LEFT, true, 100, 50);
        expect(InputEvent::Place, 100, 50, 0);
        expect(InputEvent::Buttons, 0, 0, InputEvent::Left);
        PressButton(SDL_BUTTON_RIGHT, true, 5000, -7); // outside: the edge
        expect(InputEvent::Place, Screen::LeastWidth - 1, 0, 0);
        expect(InputEvent::Buttons, 0, 0, InputEvent::Left | InputEvent::Right);
        PressButton(SDL_BUTTON_LEFT, false, 0, 0);
        expect(InputEvent::Place, 0, 0, 0);
        expect(InputEvent::Buttons, 0, 0, InputEvent::Right);
    }));
}

void ClosingItEndsAtOnceWhateverRuns()
{
    Session session;
    CHECK(session.Run([] {
        SDL_Event event = {};
        event.type = SDL_QUIT;
        SDL_PushEvent(&event);
        for (;;)
            SDL_Delay(1000);
    }));
    CHECK(session.closed);
}

void WithoutADisplayTheReasonIsGiven()
{
    Session session;
    bool worked = false;
    CHECK(!session.Run([&] { worked = true; }, "nosuchdisplay"));
    CHECK(!worked);
    CHECK(session.error.find("nosuchdisplay") != std::string::npos);
}

void ATrailFollowsThePointerAndGoesWhenItRests()
{
    Screen screen;
    screen.SetSize(Screen::LeastWidth, Screen::LeastHeight);
    screen.SetPointer({0, 0, 1, 1, {0}, {0xff}}); // a white dot
    unsigned told = 0;
    screen.Notify([&] { ++told; });
    std::vector<uint8_t> picture;
    uint64_t number = 0;
    // The columns of the first row that have a dot
    const auto dots = [&] {
        std::vector<int> found;
        CHECK(screen.TakePicture(picture, number));
        for (int x = 0; x < screen.Width(); ++x)
            if (picture[size_t(x) * Screen::ColorBytes])
                found.push_back(x);
        return found;
    };
    CHECK(dots() == (std::vector{0}));
    screen.MovePointer(10, 0);
    CHECK(dots() == (std::vector{10}));

    screen.SetTrail(2);
    for (const int x : {20, 30, 40})
    {
        screen.MovePointer(x, 0);
        dots();
    }
    told = 0;
    screen.MovePointer(50, 0);
    CHECK(dots() == (std::vector{30, 40, 50}));
    EQUAL(told, 1u); // it asks for the next picture by itself
    CHECK(dots() == (std::vector{40, 50}));
    CHECK(dots() == (std::vector{50}));
    CHECK(!screen.TakePicture(picture, number)); // and then no more

    screen.MovePointer(60, 0);
    dots();
    screen.SetTrail(0);
    CHECK(dots() == (std::vector{60}));
}

// A gamepad that SDL makes up, with the names that it gives to the parts of a real one
void AGamepadIsTheJoystick()
{
    Session session;
    CHECK(session.Run([&] {
        const int index = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
        CHECK(index >= 0);
        InputEvent event = session.Next();
        EQUAL(event.kind, InputEvent::Stick);
        EQUAL(event.code, InputEvent::Connected);
        SDL_Joystick *const pad = SDL_JoystickOpen(index);
        const auto next = [&] {
            event = session.Next();
            EQUAL(event.kind, InputEvent::Stick);
            return event;
        };
        SDL_JoystickSetVirtualAxis(pad, SDL_CONTROLLER_AXIS_LEFTX, -20000);
        EQUAL(next().x, -20000);
        SDL_JoystickSetVirtualAxis(pad, SDL_CONTROLLER_AXIS_LEFTY, 10000);
        EQUAL(next().y, 10000);
        EQUAL(event.x, -20000);
        SDL_JoystickSetVirtualAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX, 5000);
        EQUAL(next().z, 5000);
        SDL_JoystickSetVirtualButton(pad, SDL_CONTROLLER_BUTTON_A, 1);
        EQUAL(next().code, InputEvent::Connected | 1);
        SDL_JoystickSetVirtualButton(pad, SDL_CONTROLLER_BUTTON_Y, 1);
        EQUAL(next().code, InputEvent::Connected | 9);
        SDL_JoystickSetVirtualButton(pad, SDL_CONTROLLER_BUTTON_A, 0);
        EQUAL(next().code, InputEvent::Connected | 8);
        SDL_JoystickSetVirtualButton(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 1);
        EQUAL(next().x, 0x7fff);
        EQUAL(event.y, 0);
        SDL_JoystickSetVirtualButton(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 0);
        EQUAL(next().x, 0);
        SDL_JoystickClose(pad);
        SDL_JoystickDetachVirtual(index);
        while (next().code != 0) // first the buttons are released
            EQUAL(event.code & InputEvent::Connected, InputEvent::Connected);
    }));
}

const Test tests[] = {
    {"keys", KeysArriveAsScanCodes},
    {"bar", ClicksOnTheBarAreNotForWindows},
    {"drop_ends", TheEndOfADropHasNoFile},
    {"dropped", WhatIsDroppedIsInTheDrive},
    {"focus", KeysAreReleasedWhenTheWindowLosesTheFocus},
    {"shortcuts", ShortcutsAreForWindows},
    {"mouse", TheMouseArrivesAsPlacesAndButtons},
    {"trail", ATrailFollowsThePointerAndGoesWhenItRests},
    {"gamepad", AGamepadIsTheJoystick},
    {"closing", ClosingItEndsAtOnceWhateverRuns},
    {"no_display", WithoutADisplayTheReasonIsGiven},
};

} // namespace

int main(int argc, char **argv) { return RunTests(tests, argc > 1 ? argv[1] : nullptr); }
