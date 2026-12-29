// SPDX-License-Identifier: GPL-2.0-or-later
// The interrupts 16-bit code calls: the vectors, INT 21h, and what KERNEL adds
// to DOS (ending a task, the vectors of each task, news about changed files).
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "cpu/bytes.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

// These belong to each task; the others are the same for all.
constexpr uint8_t TaskVectors[] = {0x00, 0x02, 0x04, 0x06, 0x07, 0x3e, 0x75};

uint8_t *TaskVector(uint8_t *database, unsigned number)
{
    const auto found = std::find(std::begin(TaskVectors), std::end(TaskVectors), number);
    return found == std::end(TaskVectors) ? nullptr : database + tdb::Vectors + (found - std::begin(TaskVectors)) * 4;
}

// The functions of INT 21h that change files, for FileCDR
bool ChangesFiles(uint16_t ax)
{
    switch (ax >> 8)
    {
    case 0x39:
    case 0x3a:
    case 0x3c:
    case 0x41:
    case 0x56:
    case 0x5a:
    case 0x5b:
    case 0x6c:
        return true;
    default:
        return ax == 0x4301;
    }
}

} // namespace

uint32_t Kernel::Vector(unsigned number) const
{
    const uint8_t *own = current ? TaskVector(Database(*current), number) : nullptr;
    return own ? Load32(own) : vectors[number & 0xff];
}

void Kernel::SetVector(unsigned number, uint32_t handler)
{
    if (uint8_t *own = current ? TaskVector(Database(*current), number) : nullptr)
        Store32(own, handler);
    else
        vectors[number & 0xff] = handler;
}

void Kernel::SetUpVectors(const Task &task) const
{
    for (const uint8_t number : TaskVectors)
        Store32(TaskVector(Database(task), number), vectors[number]);
}

void Kernel::EnterHandler(uint32_t handler)
{
    Registers &r = guest.cpu.registers;
    uint8_t *const stack = guest.At(FarPointer(r.ss, uint16_t(r.sp() - 6)), 6);
    if (!stack)
    {
        Report("no stack for an interrupt");
        Exit(0xff);
    }
    Store16(stack, r.ip());
    Store16(stack + 2, r.cs);
    Store16(stack + 4, uint16_t(r.eflags));
    Registers::Low(r.esp, uint16_t(r.sp() - 6));
    r.cs = uint16_t(handler >> 16);
    r.eip = handler & 0xffff;
}

bool Kernel::Interrupt(unsigned number)
{
    if (HasHandler(number))
        EnterHandler(Vector(number));
    else
        DefaultInterrupt(number, guest.cpu.registers);
    return true;
}

void Kernel::DefaultInterrupt(unsigned number, Registers &r)
{
    switch (number)
    {
    case 0x20:
        Exit(0);
    case 0x21:
        DosCall(r);
        break;
    case 0x2f:
        if (r.ax() == 0x1600) // 386 Enhanced mode: no
            r.eax &= ~0xffu;
        else if (r.ax() == 0x1500) // CD-ROM drives: none
            Registers::Low(r.ebx, 0);
        break;
    case 0x31: // no DPMI functions yet
        Report("INT 31h function " + std::to_string(r.ax()) + " is missing");
        Registers::Low(r.eax, 0x8001);
        r.eflags |= Registers::Carry;
        break;
    default: // INT 3Dh, a lone FWAIT, needs nothing either.
        break;
    }
}

// The task database repeats what DOS knows of the task.
void Kernel::MirrorPlace() const
{
    if (!current)
        return;
    uint8_t *const database = Database(*current);
    const Dos::Process &process = *dos.current;
    Store32(database + tdb::TransferArea, process.transfer_area);
    database[tdb::Drive] = uint8_t(0x80 | process.place.drive);
    std::snprintf(reinterpret_cast<char *>(database + tdb::Directory), tdb::DirectorySize, "\\%s",
                  process.place.directory.c_str());
}

void Kernel::DosCall(Registers &r, bool tell)
{
    const uint16_t ax = r.ax();
    switch (ax >> 8)
    {
    case 0x00:
        Exit(0);
    case 0x4c:
        Exit(ax);
    case 0x25:
        SetVector(ax & 0xff, FarPointer(r.ds, r.dx()));
        return;
    case 0x35:
        r.es = uint16_t(Vector(ax & 0xff) >> 16);
        Registers::Low(r.ebx, uint16_t(Vector(ax & 0xff)));
        return;
    case 0x50:
        dos.Select(r.bx());
        return;
    case 0x51:
    case 0x62:
        Registers::Low(r.ebx, dos.current_psp);
        return;
    default:
        break;
    }

    // What the function of FileCDR is told: the name as given, with the drive
    // and the directory it begins at.
    std::string changed;
    tell = tell && file_change_function && ChangesFiles(ax);
    const uint32_t name_at = FarPointer(r.ds, ax >> 8 == 0x6c ? uint16_t(r.esi) : r.dx());
    const Place place = dos.current->place;
    if (!dos.Interrupt(r))
    {
        char text[60];
        std::snprintf(text, sizeof text, "INT 21h function %04X is missing", ax);
        Report(text);
    }
    MirrorPlace();
    if (!tell || r.eflags & Registers::Carry || !guest.ReadString(name_at, changed))
        return;
    std::string path(1, char('A' + place.drive));
    if (changed.size() > 1 && changed[1] == ':')
    {
        path[0] = char(changed[0] & ~0x20);
        changed.erase(0, 2);
    }
    path += ':';
    if (changed.empty() || (changed[0] != '\\' && changed[0] != '/'))
        path += '\\' + place.directory + (place.directory.empty() ? "" : "\\");
    TellFileChange(ax, path + changed);
}

void Kernel::TellFileChange(uint16_t dos_function, const std::string &path)
{
    if (!file_change_function)
        return;
    const uint32_t text = Scratch(path);
    CallGuest(file_change_function, guest.cpu.registers, {dos_function, uint16_t(text >> 16), uint16_t(text)});
}

} // namespace neo3x
