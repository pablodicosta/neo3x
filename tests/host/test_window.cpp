// SPDX-License-Identifier: GPL-2.0-or-later
// The window without a monitor: SDL's "dummy" display. What a user does with
// it has to arrive in the queue that the keyboard and mouse drivers read.
#include <SDL.h>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdlib.h>
#include <string>
#include <vector>
#include "check.h"
#include "drivers/input.h"
#include "drivers/screen.h"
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
    bool closed = false;
    std::string error;

    bool Run(const std::function<void()> &work, const char *display = "dummy")
    {
        setenv("SDL_VIDEODRIVER", display, 1);
        screen->SetSize(Screen::LeastWidth, Screen::LeastHeight);
        SDL_SetEventFilter(WithoutRealJoysticks, nullptr);
        return RunInWindow(screen, input, work, closed, error);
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

// Another window gets the key's release then: Windows must not think that Alt is still down.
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
    {"focus", KeysAreReleasedWhenTheWindowLosesTheFocus},
    {"mouse", TheMouseArrivesAsPlacesAndButtons},
    {"trail", ATrailFollowsThePointerAndGoesWhenItRests},
    {"gamepad", AGamepadIsTheJoystick},
    {"closing", ClosingItEndsAtOnceWhateverRuns},
    {"no_display", WithoutADisplayTheReasonIsGiven},
};

} // namespace

int main(int argc, char **argv) { return RunTests(tests, argc > 1 ? argv[1] : nullptr); }
