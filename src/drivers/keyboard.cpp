// SPDX-License-Identifier: GPL-2.0-or-later
// KEYBOARD: tells USER which keys are pressed, and what they mean.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include "cpu/bytes.h"
#include "cpu/native_cpu.h"
#include "drivers/drivers.h"
#include "drivers/input.h"
#include "drivers/keyboard_layout.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

constexpr uint16_t Extended = InputEvent::Extended;
// Scan codes
constexpr uint16_t LeftControl = 0x1d, RightControl = Extended | 0x1d, LeftShift = 0x2a, RightShift = 0x36,
                   LeftAlt = 0x38, RightAlt = Extended | 0x38,
                   PadStar = 0x37, NumLockCode = 0x45, ScrollLock = 0x46, AltPrintScreen = 0x54, PadSlash = 0x35,
                   FirstWindowsKey = 0x5b, LastWindowsKey = 0x5d;

struct Pressed
{
    uint8_t key;   // 0: nothing that Windows knows
    uint16_t code; // as USER is told
};

Pressed Translate(uint16_t code, bool control, bool numbers)
{
    switch (code)
    {
    case NumLockCode: // Ctrl with it is Pause on old keyboards.
        return {control ? layout::Pause : layout::NumLock, Extended | NumLockCode};
    case Extended | ScrollLock:
        return control ? Pressed{layout::Cancel, code} : Pressed{layout::Pause, NumLockCode};
    case Extended | PadStar:
        return {layout::Snapshot, 1};
    case AltPrintScreen:
        return {layout::Snapshot, 0};
    case Extended | PadSlash:
        return {layout::Divide, code};
    default:
        break;
    }
    if (code >= (Extended | FirstWindowsKey) && code <= (Extended | LastWindowsKey))
        return {layout::Unknown, code};
    const uint8_t number = numbers ? layout::NumberOf(code) : uint8_t(0);
    return {number ? number : layout::KeyOf(code & 0xff), code};
}

// The BIOS' byte about these keys, which programs read; the driver also keeps
// there whether Num Lock is on.
constexpr uint32_t BiosKeyFlags = 0x417;
constexpr uint8_t ScrollIsOn = 0x10, NumLockIsOn = 0x20, CapitalIsOn = 0x40;
constexpr uint8_t BiosFlagOf(uint16_t code)
{
    switch (code)
    {
    case RightShift:
        return 1;
    case LeftShift:
        return 2;
    case LeftControl:
    case RightControl:
        return 4;
    case LeftAlt:
    case RightAlt:
        return 8;
    default:
        return 0;
    }
}
uint8_t &BiosFlags(const Kernel &kernel) { return *kernel.guest.memory.At(BiosKeyFlags); }
void SetFlag(uint8_t &flags, uint8_t flag, bool on) { flags = uint8_t(on ? flags | flag : flags & ~flag); }

} // namespace

void Keyboard::Tell(Drivers &drivers, uint8_t key, uint16_t code, bool released) const
{
    if (!procedure || !key)
        return;
    Registers entry = drivers.kernel.guest.cpu.registers;
    Registers::Low(entry.eax, uint16_t((released ? 0x8000 : 0) | key));
    Registers::Low(entry.ebx, code);
    drivers.TellOfInput(procedure, entry);
}

void Keyboard::TellShift(Drivers &drivers, bool released) const { Tell(drivers, layout::Shift, RightShift, released); }

void Keyboard::Key(Drivers &drivers, uint16_t event)
{
    const bool released = event & InputEvent::Released;
    const uint16_t code = event & (Extended | 0x7f);
    if (code == (Extended | LeftShift) || code == (Extended | RightShift))
        return; // what some keyboards send around the arrow keys
    const bool repeated = !released && down[code];
    down[code] = !released;
    uint8_t &flags = BiosFlags(drivers.kernel);
    SetFlag(flags, BiosFlagOf(code), !released);
    bool num_lock = flags & NumLockIsOn;
    const bool shift = down[LeftShift] || down[RightShift];
    if (released && shift && (code == LeftShift || code == RightShift))
        return; // the other one is still down
    const bool on_pad = code >= layout::FirstOfPad && code <= layout::LastOfPad;
    const Pressed pressed = Translate(code, down[LeftControl] || down[RightControl], num_lock && !shift);
    if (pressed.key == layout::NumLock && !released && !repeated)
    {
        num_lock = !num_lock;
        SetFlag(flags, NumLockIsOn, num_lock);
    }

    // With Num Lock on, Shift turns the number pad back into arrow keys: for
    // Windows, Shift is released as long as such a key is down.
    if (without_shift && without_shift != code)
    {
        without_shift = 0;
        TellShift(drivers, false);
    }
    if (num_lock && shift && on_pad && !without_shift)
    {
        without_shift = code;
        TellShift(drivers, true);
    }
    Tell(drivers, pressed.key, pressed.code, released);
    if (released && without_shift == code)
    {
        without_shift = 0;
        TellShift(drivers, false);
    }
}

namespace
{

constexpr uint16_t KeyboardType = 4, FunctionKeys = 12; // 101 or 102 keys
constexpr uint16_t CodePage = 437;
constexpr uint8_t DoubleByteRanges[] = {0xff, 0xfe, 0xff, 0xfe}; // none
constexpr unsigned InformationSize = 6;
constexpr uint8_t IsDown = 0x80, IsLocked = 1; // in a table of key states

uint16_t Inquire(Kernel &kernel, uint32_t information)
{
    if (uint8_t *at = kernel.guest.At(information, InformationSize))
    {
        std::copy(std::begin(DoubleByteRanges), std::end(DoubleByteRanges), at);
        Store16(at + 4, KeyboardType);
    }
    return InformationSize;
}

// The second pointer, to USER's table of key states, is not needed: only USER
// writes there.
void Enable(Kernel &kernel, uint32_t function, uint32_t) { kernel.drivers->keyboard.Enable(function); }
void Disable(Kernel &kernel) { kernel.drivers->keyboard.Enable(0); }

// The host repeats keys. FFFFh asks whether the speed can be set.
uint16_t SetSpeed(Kernel &, uint16_t speed) { return speed == 0xffff ? uint16_t(0) : speed; }
uint16_t ScreenSwitchEnable(Kernel &, uint16_t enable) { return enable; }

uint16_t GetKeyboardType(Kernel &, uint16_t question)
{
    return question == 0 ? KeyboardType : question == 2 ? FunctionKeys : uint16_t(0);
}
uint16_t GetKbCodePage(Kernel &) { return CodePage; }

uint16_t MapVirtualKey(Kernel &, uint16_t code, uint16_t question)
{
    switch (question)
    {
    case 0:
        return layout::ScanCodeOf(code);
    case 1:
        return layout::KeyOf(code);
    case 2:
        return layout::CharacterOf(code);
    default:
        return code;
    }
}

uint16_t VkKeyScan(Kernel &, uint16_t character) { return uint16_t(layout::KeyFor(uint8_t(character))); }

// The scan code, and in DX what has to be held: 2 Shift, 4 Ctrl
uint32_t OemKeyScan(Kernel &, uint16_t character)
{
    const int key = layout::KeyForOem(uint8_t(character));
    return key < 0 ? 0xffffffff : uint32_t(key >> 8 << 1) << 16 | layout::ScanCodeOf(key & 0xff);
}

uint16_t ToAscii(Kernel &kernel, uint16_t key, uint16_t scan_code, uint32_t states, uint32_t characters, uint16_t)
{
    constexpr uint16_t released = 0x8000;
    const uint8_t *state = kernel.guest.At(states, 256);
    uint8_t *const at = kernel.guest.At(characters, 2);
    if (!state || !at || scan_code & released)
        return 0;
    // With key 0, USER only wants the keyboard's lights to follow its table.
    uint8_t &flags = BiosFlags(kernel);
    if (!key)
        SetFlag(flags, NumLockIsOn, state[layout::NumLock] & IsLocked);
    const int character = layout::CharacterOf(key, {bool(state[layout::Shift] & IsDown), bool(state[layout::Control] & IsDown),
                                                    bool(state[layout::Menu] & IsDown), bool(state[layout::Capital] & IsLocked)});
    if (character < 0)
    {
        SetFlag(flags, CapitalIsOn, state[layout::Capital] & IsLocked);
        SetFlag(flags, ScrollIsOn, state[layout::Scroll] & IsLocked);
        return 0;
    }
    Store16(at, unsigned(character));
    return 1;
}

uint16_t GetKeyNameText(Kernel &kernel, uint32_t parameter, uint32_t buffer, uint16_t room)
{
    const std::string name = layout::NameOf(parameter >> 16 & 0x3ff);
    kernel.guest.WriteString(buffer, name, room);
    return uint16_t(std::min<size_t>(name.size(), room));
}

// Both places may be the same.
void Convert(const Kernel &kernel, uint32_t from, uint32_t to, uint32_t size, uint8_t (*convert)(uint8_t))
{
    const uint8_t *source = kernel.guest.At(from, size);
    uint8_t *const target = kernel.guest.At(to, size);
    if (source && target)
        std::transform(source, source + size, target, convert);
}
uint16_t ConvertString(const Kernel &kernel, uint32_t from, uint32_t to, uint8_t (*convert)(uint8_t))
{
    std::string text;
    if (kernel.guest.ReadString(from, text))
        Convert(kernel, from, to, uint32_t(text.size()) + 1, convert);
    return 0xffff;
}

uint16_t AnsiToOem(Kernel &kernel, uint32_t from, uint32_t to) { return ConvertString(kernel, from, to, layout::OemOf); }
uint16_t OemToAnsi(Kernel &kernel, uint32_t from, uint32_t to) { return ConvertString(kernel, from, to, layout::AnsiOf); }

constexpr uint32_t WholeSegment = 0x10000; // a size of 0
void AnsiToOemBuff(Kernel &kernel, uint32_t from, uint32_t to, uint16_t size)
{
    Convert(kernel, from, to, size ? size : WholeSegment, layout::OemOf);
}
void OemToAnsiBuff(Kernel &kernel, uint32_t from, uint32_t to, uint16_t size)
{
    Convert(kernel, from, to, size ? size : WholeSegment, layout::AnsiOf);
}

} // namespace

void AddKeyboardDriver(Exports &table)
{
    table.Add(1, "INQUIRE", Inquire);
    table.Add(2, "ENABLE", Enable);
    table.Add(3, "DISABLE", Disable);
    table.Add(4, "TOASCII", ToAscii);
    table.Add(5, "ANSITOOEM", AnsiToOem);
    table.Add(6, "OEMTOANSI", OemToAnsi);
    table.Add(7, "SETSPEED", SetSpeed);
    table.Add(100, "SCREENSWITCHENABLE", ScreenSwitchEnable);
    table.Add(128, "OEMKEYSCAN", OemKeyScan);
    table.Add(129, "VKKEYSCAN", VkKeyScan);
    table.Add(130, "GETKEYBOARDTYPE", GetKeyboardType);
    table.Add(131, "MAPVIRTUALKEY", MapVirtualKey);
    table.Add(132, "GETKBCODEPAGE", GetKbCodePage);
    table.Add(133, "GETKEYNAMETEXT", GetKeyNameText);
    table.Add(134, "ANSITOOEMBUFF", AnsiToOemBuff);
    table.Add(135, "OEMTOANSIBUFF", OemToAnsiBuff);
}

} // namespace neo3x
