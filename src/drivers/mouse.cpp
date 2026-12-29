// SPDX-License-Identifier: GPL-2.0-or-later
// MOUSE: a mouse with two buttons that tells how far it moved, or where the
// pointer of the host is.
#include <cstdint>
#include <iterator>
#include "cpu/bytes.h"
#include "cpu/native_cpu.h"
#include "drivers/drivers.h"
#include "drivers/input.h"
#include "drivers/screen.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

constexpr uint16_t ButtonCount = 2;
// What happened: AX of the function that USER gives
constexpr uint16_t Moved = 1, LeftDown = 2, LeftUp = 4, RightDown = 8, RightUp = 0x10, ToPlace = 0x8000;
// With ToPlace, BX and CX go from 0 to this over the whole screen.
constexpr int PlaceRange = 0x10000;

// There is one, it tells distances, its buttons, 30 messages a second, the two
// speeds for acceleration, and fields that nobody uses
constexpr uint16_t Information[] = {0xffff, ButtonCount, 30, 2, 2, 0, 0, 0};

uint16_t Inquire(Kernel &kernel, uint32_t information)
{
    uint8_t *const at = kernel.guest.At(information, sizeof Information);
    for (unsigned i = 0; at && i < std::size(Information); ++i)
        Store16(at + i * 2, Information[i]);
    return sizeof Information;
}

void Enable(Kernel &kernel, uint32_t function) { kernel.drivers->mouse.Enable(function); }
void Disable(Kernel &kernel) { kernel.drivers->mouse.Enable(0); }

} // namespace

void Mouse::Event(Drivers &drivers, const InputEvent &event)
{
    const auto tell = [&](uint16_t what, int16_t x, int16_t y) {
        Registers entry = drivers.kernel.guest.cpu.registers;
        Registers::Low(entry.eax, what);
        Registers::Low(entry.ebx, uint16_t(x));
        Registers::Low(entry.ecx, uint16_t(y));
        Registers::Low(entry.edx, ButtonCount);
        entry.esi = entry.edi = 0;
        if (procedure)
            drivers.TellOfInput(procedure, entry);
    };
    if (event.kind == InputEvent::Move)
    {
        tell(Moved, event.x, event.y);
        return;
    }
    if (event.kind == InputEvent::Place)
    {
        // The middle of the pixel
        const Screen &screen = *drivers.display.screen;
        tell(Moved | ToPlace, int16_t((2 * event.x + 1) * (PlaceRange / 2) / screen.Width()),
             int16_t((2 * event.y + 1) * (PlaceRange / 2) / screen.Height()));
        return;
    }
    const uint16_t before = buttons;
    buttons = event.code;
    const auto changed = uint16_t(before ^ buttons);
    if (changed & InputEvent::Left)
        tell(buttons & InputEvent::Left ? LeftDown : LeftUp, 0, 0);
    if (changed & InputEvent::Right)
        tell(buttons & InputEvent::Right ? RightDown : RightUp, 0, 0);
}

void AddMouseDriver(Exports &table)
{
    table.Add(1, "INQUIRE", Inquire);
    table.Add(2, "ENABLE", Enable);
    table.Add(3, "DISABLE", Disable);
}

} // namespace neo3x
