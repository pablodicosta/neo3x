// SPDX-License-Identifier: GPL-2.0-or-later
#include "host/window.h"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "dos/files.h"
#include "drivers/input.h"
#include "drivers/screen.h"
#include "host/canvas.h"
#include "host/disks.h"
#include "host/file_chooser.h"
#include "host/status_bar.h"

namespace neo3x
{

namespace
{

constexpr uint32_t LeastPause = 8; // milliseconds between two pictures

// The scan code (set 1) of a key by its place on the keyboard, or 0
uint16_t ScanCode(SDL_Scancode key)
{
    constexpr uint16_t E = InputEvent::Extended;
    static constexpr uint16_t codes[] = {
        // From SDL_SCANCODE_A: the letters, 1 to 0
        0x1e, 0x30, 0x2e, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18, 0x19, 0x10, 0x13, 0x1f, 0x14, 0x16,
        0x2f, 0x11, 0x2d, 0x15, 0x2c, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b,
        // Enter, Esc, Backspace, Tab, Space, - = [ ] \ and the same key on other keyboards, ; ' ` , . / Caps Lock
        0x1c, 0x01, 0x0e, 0x0f, 0x39, 0x0c, 0x0d, 0x1a, 0x1b, 0x2b, 0x2b, 0x27, 0x28, 0x29, 0x33, 0x34, 0x35, 0x3a,
        // F1 to F12, Print Screen, Scroll Lock, Pause
        0x3b, 0x3c, 0x3d, 0x3e, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44, 0x57, 0x58, E | 0x37, 0x46, E | 0x46,
        // Insert, Home, Page Up, Delete, End, Page Down, right, left, down, up
        E | 0x52, E | 0x47, E | 0x49, E | 0x53, E | 0x4f, E | 0x51, E | 0x4d, E | 0x4b, E | 0x50, E | 0x48,
        // The keypad: Num Lock / * - + Enter, 1 to 9, 0 and the point
        0x45, E | 0x35, 0x37, 0x4a, 0x4e, E | 0x1c, 0x4f, 0x50, 0x51, 0x4b, 0x4c, 0x4d, 0x47, 0x48, 0x49, 0x52, 0x53,
        // The key beside the left Shift on European keyboards, Menu
        0x56, E | 0x5d};
    // Left Ctrl, Shift, Alt and Windows, and the right ones
    static constexpr uint16_t shifts[] = {0x1d, 0x2a, 0x38, E | 0x5b, E | 0x1d, 0x36, E | 0x38, E | 0x5c};
    if (key >= SDL_SCANCODE_A && key < SDL_SCANCODE_A + int(std::size(codes)))
        return codes[key - SDL_SCANCODE_A];
    return key >= SDL_SCANCODE_LCTRL && key <= SDL_SCANCODE_RGUI ? shifts[key - SDL_SCANCODE_LCTRL] : 0;
}

struct Destroy
{
    void operator()(SDL_Window *window) const { SDL_DestroyWindow(window); }
    void operator()(SDL_Renderer *renderer) const { SDL_DestroyRenderer(renderer); }
    void operator()(SDL_Texture *texture) const { SDL_DestroyTexture(texture); }
};

class MonitorWindow
{
  public:
    MonitorWindow(Screen &shown, InputQueue &queue, std::shared_ptr<Disks> own, const RasterFont &font)
        : screen(shown), input(queue), disks(std::move(own)), bar(disks, font, shown.Width(), shown.Height())
    {
        bar.on_choose = [this](Files::Kind kind, bool folder) { Choose(kind, folder); };
    }

    bool Open(std::string &error)
    {
        const int width = screen.Width(), height = screen.Height() + StatusBar::Height;
        // Smaller if the desktop has no room for all of it
        double scale = 1;
        SDL_Rect room;
        if (!SDL_GetDisplayUsableBounds(0, &room) && room.w > 0 && room.h > 0)
            scale = std::min({1.0, double(room.w) / width, double(room.h) / height});
        SDL_SetHint(SDL_HINT_ALLOW_ALT_TAB_WHILE_GRABBED, "0"); // Windows has it then (AskForShortcuts)
        window.reset(SDL_CreateWindow("neo3x", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, int(width * scale), int(height * scale),
                                      SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI));
        if (window)
            renderer.reset(SDL_CreateRenderer(window.get(), -1, 0));
        if (renderer)
            texture.reset(SDL_CreateTexture(renderer.get(), SDL_PIXELFORMAT_BGR24, SDL_TEXTUREACCESS_STREAMING, width, screen.Height()));
        if (!texture || SDL_RenderSetLogicalSize(renderer.get(), width, height))
        {
            error = SDL_GetError();
            return false;
        }
        SDL_ShowCursor(SDL_DISABLE); // Windows draws its own; over the bar there is the host's.
        ShowDisks();
        return true;
    }

    // In the title: the user has to see which one is in the drive.
    void ShowDisks()
    {
        const std::string title = disks->Title();
        SDL_SetWindowTitle(window.get(), title.empty() ? "neo3x" : ("neo3x - " + title).c_str());
        bar.Update();
        bar_changed = true;
    }
    // Whether the bar has to be drawn again, since the last question
    bool TakeBarChange() { return std::exchange(bar_changed, false); }
    // The event that comes when the user has chosen files
    void TellOfChoice(uint32_t event) { chosen_event = event; }
    void TakeChoice()
    {
        Chosen now;
        {
            const std::lock_guard lock(choice->mutex);
            now = std::move(choice->chosen);
        }
        std::string error;
        if (!now.error.empty())
            Complain("The desktop's dialog for files cannot be shown. Drop the image or folder on this window instead.", now.error);
        else if (!now.files.empty() && !disks->ReplaceKind(now.kind, now.files, error))
            Complain(NoDisk, error);
    }
    // Files come one by one. The last event has none: what stands there then is no pointer.
    void Dropped(const SDL_DropEvent &event)
    {
        if (event.type != SDL_DROPCOMPLETE)
        {
            if (event.type == SDL_DROPFILE)
                dropped.emplace_back(event.file);
            SDL_free(event.file);
            return;
        }
        std::string error;
        if (!dropped.empty() && !disks->Replace(std::exchange(dropped, {}), error))
            Complain(NoDisk, error);
    }

    void Show()
    {
        std::vector<uint8_t> picture;
        if (screen.TakePicture(picture, number))
            SDL_UpdateTexture(texture.get(), nullptr, picture.data(), screen.Width() * int(Screen::ColorBytes));
        // Sharp pixels when each becomes the same number of the monitor's
        float scale = 1;
        SDL_RenderGetScale(renderer.get(), &scale, nullptr);
        SDL_SetTextureScaleMode(texture.get(), scale == std::floor(scale) ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
        SDL_SetRenderDrawColor(renderer.get(), 0, 0, 0, SDL_ALPHA_OPAQUE);
        SDL_RenderClear(renderer.get());
        const SDL_Rect place = {0, 0, screen.Width(), screen.Height()};
        SDL_RenderCopy(renderer.get(), texture.get(), nullptr, &place);
        Show(bar.Draw(), 0, screen.Height());
        if (bar.IsOpen())
            Show(bar.DrawList(), bar.ListPlace().x, bar.ListPlace().y);
        SDL_RenderPresent(renderer.get());
    }

    // Also the repetitions of a key that is held down, which a PC's keyboard sends too
    void Key(const SDL_KeyboardEvent &event)
    {
        const SDL_Scancode key = event.keysym.scancode;
        const bool pressed = event.state == SDL_PRESSED;
        if (pressed && key == SDL_SCANCODE_ESCAPE && bar.IsOpen())
        {
            bar.Close();
            bar_changed = true;
            return;
        }
        PutKey(key, pressed);
        AskForShortcuts();
    }
    void ReleaseKeys()
    {
        for (size_t key = 0; key < down.size(); ++key)
            if (down[key])
                PutKey(SDL_Scancode(key), false);
        AskForShortcuts();
    }
    void PointerMoved(int x, int y)
    {
        // What began in Windows' part, such as moving a window, stays there until the button goes up.
        const bool over_bar = !buttons && bar.Covers(x, y);
        if (over_bar != std::exchange(was_over_bar, over_bar))
            SDL_ShowCursor(over_bar ? SDL_ENABLE : SDL_DISABLE);
        bar_changed |= bar.Point(x, y);
        if (!over_bar)
            MovePointer(x, y);
    }
    void MovePointer(int x, int y)
    {
        InputEvent event;
        event.kind = InputEvent::Place;
        event.x = int16_t(std::clamp(x, 0, screen.Width() - 1));
        event.y = int16_t(std::clamp(y, 0, screen.Height() - 1));
        input.Put(event);
    }
    void Button(const SDL_MouseButtonEvent &event)
    {
        const uint16_t button = event.button == SDL_BUTTON_LEFT ? InputEvent::Left : event.button == SDL_BUTTON_RIGHT ? InputEvent::Right : 0;
        if (!button)
            return;
        // Of a click on the bar, Windows gets neither part.
        if (event.state == SDL_PRESSED && !buttons && (button == InputEvent::Left ? bar.Click(event.x, event.y) : bar.Covers(event.x, event.y)))
        {
            for_bar |= button;
            bar_changed = true;
            return;
        }
        if (event.state != SDL_PRESSED && for_bar & button)
        {
            for_bar = uint16_t(for_bar & ~button);
            return;
        }
        MovePointer(event.x, event.y);
        buttons = uint16_t(event.state == SDL_PRESSED ? buttons | button : buttons & ~button);
        SDL_CaptureMouse(buttons ? SDL_TRUE : SDL_FALSE); // so that the release arrives from outside too
        InputEvent change;
        change.kind = InputEvent::Buttons;
        change.code = buttons;
        input.Put(change);
    }

  private:
    // What the thread of the dialog leaves here for the window's; it may outlive the window.
    struct Chosen
    {
        Files::Kind kind = Files::Kind::Floppy;
        std::vector<std::filesystem::path> files;
        std::string error;
    };
    struct Choice
    {
        std::mutex mutex;
        Chosen chosen;
    };
    void Choose(Files::Kind kind, bool folder) const
    {
        const bool is_floppy = kind == Files::Kind::Floppy;
        FileQuestion question;
        question.title = is_floppy ? "A disk for drive A:" : "A CD";
        question.folder = folder;
        question.kind = is_floppy ? "Images of floppies" : "Images of CDs";
        question.patterns = is_floppy ? std::vector<std::string>{"*.img", "*.ima", "*.dsk", "*.flp", "*.vfd"} : std::vector<std::string>{"*.iso", "*.cue", "*.bin", "*.img", "*.mdf"};
        AskForFiles(question, [kind, left = choice, event = chosen_event](const std::vector<std::filesystem::path> &files, const std::string &error) {
            {
                const std::lock_guard lock(left->mutex);
                left->chosen = {kind, files, error};
            }
            SDL_Event told = {};
            told.type = event;
            SDL_PushEvent(&told);
        });
    }
    static constexpr const char *NoDisk = "Only floppy images, CD images and folders can be put in a drive.";
    // What the user has to know, and below it what happened exactly
    void Complain(const std::string &message, const std::string &details)
    {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "neo3x", (message + "\n\nDetails: " + details).c_str(), window.get());
    }
    void Show(const Canvas &canvas, int x, int y)
    {
        const std::unique_ptr<SDL_Texture, Destroy> drawn(
            SDL_CreateTexture(renderer.get(), SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, canvas.Width(), canvas.Height()));
        SDL_UpdateTexture(drawn.get(), nullptr, canvas.Pixels(), canvas.Width() * int(sizeof(uint32_t)));
        SDL_ScaleMode mode = SDL_ScaleModeNearest;
        SDL_GetTextureScaleMode(texture.get(), &mode);
        SDL_SetTextureScaleMode(drawn.get(), mode);
        const SDL_Rect place = {x, y, canvas.Width(), canvas.Height()};
        SDL_RenderCopy(renderer.get(), drawn.get(), nullptr, &place);
    }
    // Windows has shortcuts that the desktop has too, such as Alt+Tab and Ctrl+Esc. While Alt or Ctrl is down, all keys are
    // for Windows. Not always: then the keys for the volume, and those of the desktop's own menu, would do nothing.
    void AskForShortcuts()
    {
        const bool wanted = down[SDL_SCANCODE_LALT] || down[SDL_SCANCODE_RALT] || down[SDL_SCANCODE_LCTRL] || down[SDL_SCANCODE_RCTRL];
        if (wanted != std::exchange(has_shortcuts, wanted))
            SDL_SetWindowKeyboardGrab(window.get(), wanted ? SDL_TRUE : SDL_FALSE);
    }
    void PutKey(SDL_Scancode key, bool pressed)
    {
        const uint16_t code = ScanCode(key);
        if (!code || (!pressed && !down[key]))
            return;
        down[key] = pressed;
        InputEvent event;
        event.code = uint16_t(code | (pressed ? 0 : InputEvent::Released));
        input.Put(event);
    }

    Screen &screen;
    InputQueue &input;
    std::shared_ptr<Disks> disks;
    std::vector<std::filesystem::path> dropped;
    std::unique_ptr<SDL_Window, Destroy> window;
    std::unique_ptr<SDL_Renderer, Destroy> renderer;
    std::unique_ptr<SDL_Texture, Destroy> texture;
    uint64_t number = 0; // of the picture that is shown
    std::array<bool, SDL_NUM_SCANCODES> down = {};
    uint16_t buttons = 0, for_bar = 0; // that are down, for Windows and for the bar
    StatusBar bar;
    bool bar_changed = true, was_over_bar = false, has_shortcuts = false;
    const std::shared_ptr<Choice> choice = std::make_shared<Choice>();
    uint32_t chosen_event = 0;
};

// The first joystick or gamepad that is there. SDL knows what most gamepads have where:
// the left stick or the cross is the stick, and the four buttons for the right thumb
// are 1 to 4: below, right, left, above.
class HostJoystick
{
  public:
    explicit HostJoystick(std::shared_ptr<InputQueue> queue) : input(std::move(queue)) {}
    void Serve(const SDL_Event &event)
    {
        if (event.type == SDL_JOYDEVICEADDED && !joystick && !gamepad)
            Open(event.jdevice.which);
        else if ((!joystick && !gamepad) || event.type == SDL_JOYDEVICEADDED || event.jdevice.which != number || !Change(event))
            return;
        state.kind = InputEvent::Stick;
        input->Put(state);
    }

  private:
    void Open(int which)
    {
        if (SDL_IsGameController(which))
            gamepad.reset(SDL_GameControllerOpen(which));
        else
            joystick.reset(SDL_JoystickOpen(which));
        number = SDL_JoystickGetDeviceInstanceID(which);
        state = {};
        state.code = joystick || gamepad ? InputEvent::Connected : 0;
    }

    // Whether the event says something new
    bool Change(const SDL_Event &event)
    {
        switch (event.type)
        {
        case SDL_JOYDEVICEREMOVED:
            joystick.reset();
            gamepad.reset();
            state = {};
            return true;
        case SDL_CONTROLLERAXISMOTION: return gamepad && Axis(event.caxis.axis, event.caxis.value);
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP: return gamepad && GamepadButton(event.cbutton.button, event.cbutton.state == SDL_PRESSED);
        case SDL_JOYAXISMOTION: return joystick && Axis(event.jaxis.axis, event.jaxis.value);
        case SDL_JOYHATMOTION:
        {
            const uint8_t hat = event.jhat.value;
            return joystick && Cross(hat & SDL_HAT_LEFT, hat & SDL_HAT_RIGHT, hat & SDL_HAT_UP, hat & SDL_HAT_DOWN);
        }
        default: return joystick && Button(event.jbutton.button, event.jbutton.state == SDL_PRESSED);
        }
    }

    // The first three, which are the left stick and the right one's first in both views
    bool Axis(unsigned axis, int16_t value)
    {
        if (axis > 2)
            return false;
        int16_t &place = axis == 0 ? state.x : axis == 1 ? state.y : state.z;
        return std::exchange(place, value) != value;
    }

    bool Button(unsigned button, bool pressed)
    {
        if (button > 3)
            return false;
        const auto bit = uint16_t(1U << button);
        state.code = uint16_t(pressed ? state.code | bit : state.code & ~bit);
        return true;
    }

    bool Cross(bool left, bool right, bool up, bool down)
    {
        constexpr int16_t Most = 0x7fff;
        const auto place = [](bool less, bool more) { return int16_t(less == more ? 0 : less ? -Most : Most); };
        state.x = place(left, right);
        state.y = place(up, down);
        return true;
    }

    bool GamepadButton(unsigned button, bool pressed)
    {
        if (button < SDL_CONTROLLER_BUTTON_DPAD_UP || button > SDL_CONTROLLER_BUTTON_DPAD_RIGHT)
            return Button(button, pressed); // SDL's first four are the ones for the thumb
        const auto is_down = [&](SDL_GameControllerButton one) { return SDL_GameControllerGetButton(gamepad.get(), one) != 0; };
        return Cross(is_down(SDL_CONTROLLER_BUTTON_DPAD_LEFT), is_down(SDL_CONTROLLER_BUTTON_DPAD_RIGHT), is_down(SDL_CONTROLLER_BUTTON_DPAD_UP),
                     is_down(SDL_CONTROLLER_BUTTON_DPAD_DOWN));
    }

    struct Close
    {
        void operator()(SDL_Joystick *one) const { SDL_JoystickClose(one); }
        void operator()(SDL_GameController *one) const { SDL_GameControllerClose(one); }
    };
    std::shared_ptr<InputQueue> input;
    std::unique_ptr<SDL_Joystick, Close> joystick; // one of the two
    std::unique_ptr<SDL_GameController, Close> gamepad;
    SDL_JoystickID number = 0;
    InputEvent state;
};

// Serves the window until it is closed (true) or the work is done.
bool Serve(MonitorWindow &window, HostJoystick &joystick, uint32_t changed, uint32_t done, uint32_t other_disk, uint32_t chosen)
{
    bool due = true;
    uint32_t last = 0;
    for (;;)
    {
        const uint32_t since = SDL_GetTicks() - last;
        if (due && since >= LeastPause)
        {
            window.Show();
            last = SDL_GetTicks();
            due = false;
        }
        SDL_Event event;
        if (!(due ? SDL_WaitEventTimeout(&event, int(LeastPause - std::min(since, LeastPause - 1))) : SDL_WaitEvent(&event)))
            continue;
        if (event.type == done)
            return false;
        if (event.type == changed)
            due = true;
        if (event.type == other_disk)
            window.ShowDisks();
        if (event.type == chosen)
            window.TakeChoice();
        switch (event.type)
        {
        case SDL_QUIT: return true;
        case SDL_KEYDOWN:
        case SDL_KEYUP: window.Key(event.key); break;
        case SDL_MOUSEMOTION: window.PointerMoved(event.motion.x, event.motion.y); break;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP: window.Button(event.button); break;
        case SDL_WINDOWEVENT:
            due = true;
            if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST)
                window.ReleaseKeys();
            break;
        case SDL_DROPFILE:
        case SDL_DROPTEXT: // not used, but it has to be freed
        case SDL_DROPCOMPLETE: window.Dropped(event.drop); break;
        case SDL_JOYDEVICEADDED:
        case SDL_JOYDEVICEREMOVED:
        case SDL_JOYAXISMOTION:
        case SDL_JOYHATMOTION:
        case SDL_JOYBUTTONDOWN:
        case SDL_JOYBUTTONUP:
        case SDL_CONTROLLERAXISMOTION:
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP: joystick.Serve(event); break;
        default: break;
        }
        due |= window.TakeBarChange();
    }
}

void PushEvent(uint32_t type)
{
    SDL_Event event = {};
    event.type = type;
    SDL_PushEvent(&event);
}

} // namespace

bool RunInWindow(const std::shared_ptr<Screen> &screen, const std::shared_ptr<InputQueue> &input, const std::shared_ptr<Disks> &disks,
                 const RasterFont &font, const std::function<void()> &work, bool &closed, std::string &error)
{
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1"); // Ctrl-C in a terminal ends neo3x.
    if (SDL_Init(SDL_INIT_VIDEO))
    {
        error = SDL_GetError();
        return false;
    }
    {
        SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER); // without it there is no joystick, and that is all
        HostJoystick joystick(input);
        MonitorWindow window(*screen, *input, disks, font);
        if (!window.Open(error))
        {
            SDL_Quit();
            return false;
        }
        const uint32_t changed = SDL_RegisterEvents(4), done = changed + 1, other_disk = changed + 2, chosen = changed + 3;
        window.TellOfChoice(chosen);
        screen->Notify([changed] { PushEvent(changed); });
        disks->Notify([other_disk] { PushEvent(other_disk); });
        input->SetOpen(true);
        std::thread worker([&] {
            work();
            PushEvent(done);
        });
        closed = Serve(window, joystick, changed, done, other_disk, chosen);
        screen->Notify({});
        disks->Notify({});
        if (closed)
            worker.detach();
        else
            worker.join();
    }
    // Not the sound: SDL would wait for its threads, and one may have got stuck
    // (docs/DRIVERS.md). It ends with neo3x.
    SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER);
    return true;
}

} // namespace neo3x
