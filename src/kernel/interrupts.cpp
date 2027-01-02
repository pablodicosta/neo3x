// SPDX-License-Identifier: GPL-2.0-or-later
// The interrupts 16-bit code calls: the vectors, INT 21h, and what KERNEL adds
// to DOS (ending a task, the vectors of each task, news about changed files).
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string.h>
#include <string>
#include <utility>
#include "cpu/bytes.h"
#include "cpu/instruction.h"
#include "cpu/ldt.h"
#include "cpu/native_cpu.h"
#include "dos/dos.h"
#include "kernel/kernel.h"
#include "kernel/task.h"

namespace neo3x
{

namespace
{

// These belong to each task; the others are the same for all.
constexpr uint8_t TaskVectors[] = {0x00, 0x02, 0x04, 0x06, 0x07, 0x3e, 0x75};
// For the name of a program and, 80h behind it, its parameters: 256 bytes of the memory below 1 MB
constexpr uint32_t InBetween = 0x800;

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

// Programs reach the BIOS data with the selector 0040h, without asking for
// one. On Linux that is a selector of the system, which faults: this does what
// the instruction does, with a selector of neo3x's own for the same memory.
bool Kernel::LoadBiosSelector(const Event &event)
{
    constexpr unsigned GeneralProtection = 13, BiosData = 0x40;
    if (event.kind != Event::Exception || event.number != GeneralProtection || (event.error & 0xfffc) != BiosData)
        return false;
    Registers &r = guest.cpu.registers;
    uint16_t *const segments[] = {&r.es, &r.cs, &r.ss, &r.ds, &r.fs, &r.gs};
    const auto code = CodeAt(r.cs, r.ip());
    const auto after = uint16_t(r.ip() + SkippableLength(code));
    const uint8_t *instruction = code.data();
    const uint16_t *segment = nullptr; // given by a prefix: 26h, 2Eh, 36h, 3Eh
    for (; instruction < code.end() - 4 && (*instruction & 0xe7) == 0x26; ++instruction)
        segment = segments[*instruction >> 3 & 3];
    const uint8_t opcode = instruction[0], mode = instruction[1] >> 6, field = instruction[1] >> 3 & 7, place = instruction[1] & 7;
    switch (opcode)
    {
    case 0x07: // POP ES
    case 0x1f: // POP DS
        *segments[opcode >> 3] = bios_selector;
        Registers::Low(r.esp, uint16_t(r.sp() + 2));
        r.eip = after;
        return true;
    case 0x8e: // MOV segment, word
    case 0xc4: // LES register, pointer
    case 0xc5: // LDS
        break;
    default:
        return false;
    }
    const bool direct = mode == 0 && place == 6; // only an offset, no register
    if (opcode == 0x8e)
    {
        if (field >= std::size(segments))
            return false;
        *segments[field] = bios_selector;
        r.eip = after;
        return true;
    }
    const uint32_t bases[] = {r.ebx + r.esi, r.ebx + r.edi, r.ebp + r.esi, r.ebp + r.edi, r.esi, r.edi, r.ebp, r.ebx};
    const bool on_stack = place == 2 || place == 3 || (place == 6 && !direct);
    const uint32_t offset = (direct ? 0 : bases[place]) + (mode == 1   ? uint32_t(int8_t(instruction[2]))
                                                           : mode == 2 || direct ? Load16(instruction + 2)
                                                                                 : 0u);
    const uint8_t *pointer = guest.At(FarPointer(segment ? *segment : on_stack ? r.ss : r.ds, uint16_t(offset)), 4);
    uint32_t *const registers[] = {&r.eax, &r.ecx, &r.edx, &r.ebx, &r.esp, &r.ebp, &r.esi, &r.edi};
    if (!pointer || mode == 3)
        return false;
    Registers::Low(*registers[field], Load16(pointer));
    (opcode == 0xc4 ? r.es : r.ds) = bios_selector;
    r.eip = after;
    return true;
}

// Whether the coprocessor's last instruction can be in this segment; then `operand` is the
// segment of what it reads or writes in memory.
bool IsCalculation(const Guest &guest, uint16_t segment, uint16_t &operand)
{
    constexpr unsigned MostPrefixes = 4, FirstOfCoprocessor = 0xd8, OperationMask = 0x7ff;
    const Registers &r = guest.cpu.registers;
    const auto at = uint16_t(guest.cpu.fpu.rip);
    const unsigned operation = guest.cpu.fpu.fop & OperationMask; // the lower bits of its two bytes
    uint16_t given = 0;
    for (unsigned i = 0; i <= MostPrefixes; ++i)
    {
        const uint8_t *const code = guest.At(FarPointer(segment, uint16_t(at + i)), 2);
        if (!code)
            return false;
        const unsigned mode = code[1] >> 6, base = code[1] & 7;
        switch (code[0])
        {
        case 0x26: given = r.es; break;
        case 0x2e: given = segment; break;
        case 0x36: given = r.ss; break;
        case 0x3e: given = r.ds; break;
        case 0x64: given = r.fs; break;
        case 0x65: given = r.gs; break;
        default:
            if (code[0] != (FirstOfCoprocessor | operation >> 8) || code[1] != (operation & 0xff))
                return false;
            operand = given                                                 ? given
                      : base == 2 || base == 3 || (base == 6 && mode) ? r.ss // those with BP
                                                                            : r.ds;
            return true;
        }
    }
    return false;
}

// An error of the coprocessor is interrupt 75h on a PC, and no fault. WIN87EM.DLL has its
// function there: docs/KERNEL.md, "Errors of the coprocessor".
bool Kernel::ServeCoprocessor(const Event &event)
{
    constexpr unsigned GeneralProtection = 13, CoprocessorError = 16, CoprocessorInterrupt = 0x75;
    constexpr uint8_t FirstOfCoprocessor = 0xd8;
    Registers &r = guest.cpu.registers;
    if (event.kind != Event::Exception)
        return false;
    if (event.number == CoprocessorError && HasHandler(CoprocessorInterrupt))
    {
        FindCalculation();
        EnterHandler(Vector(CoprocessorInterrupt));
        return true;
    }
    if (event.number != GeneralProtection || event.error)
        return false;
    const uint8_t *const code = guest.At(FarPointer(r.cs, r.ip()), 1);
    // It reads the instruction that failed, and repeats a copy of it, with DS as the coprocessor told it.
    const bool repeats = code && (code[0] & FirstOfCoprocessor) == FirstOfCoprocessor && failed_calculation.operand;
    const Module *const module = ModuleOf(r.cs);
    if (r.ds & ~3 || !(repeats || (failed_calculation.code && module && module->name == "WIN87EM")))
        return false;
    r.ds = std::exchange(repeats ? failed_calculation.operand : failed_calculation.code, uint16_t(0));
    return true;
}

// Modern processors tell the offsets of the failed instruction and of its operand, but not
// the segments any more. It is in the code that runs, or, as an error comes only with the
// next instruction for the coprocessor, in code that called it: a word on the stack.
void Kernel::FindCalculation()
{
    constexpr unsigned MostWords = 32;
    const Registers &r = guest.cpu.registers;
    failed_calculation = {r.cs, r.ds};
    if (IsCalculation(guest, r.cs, failed_calculation.operand))
        return;
    for (unsigned i = 0; i < MostWords; ++i)
    {
        const uint8_t *const word = guest.At(FarPointer(r.ss, uint16_t(r.sp() + i * 2)), 2);
        const uint16_t selector = word ? Load16(word) : uint16_t(0);
        const Segment *const segment = guest.ldt.Find(selector);
        if (segment && segment->code && IsCalculation(guest, selector, failed_calculation.operand))
        {
            failed_calculation.code = selector;
            return;
        }
    }
}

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
        Report(CallerPlace() + " was ended: its stack has no room for an interrupt");
        Exit(0xff);
    }
    Store16(stack, r.ip());
    Store16(stack + 2, r.cs);
    Store16(stack + 4, uint16_t(r.eflags));
    Registers::Low(r.esp, uint16_t(r.sp() - 6));
    r.cs = uint16_t(handler >> 16);
    r.eip = handler & 0xffff;
}

void Kernel::DebugBreak()
{
    constexpr unsigned Breakpoint = 3;
    if (!HasHandler(Breakpoint) && catchers.all.empty())
        return;
    // Its function sees that the interrupt was in KERNEL, and behind it on the
    // stack who called KERNEL.
    Registers &r = guest.cpu.registers;
    if (uint8_t *const stack = guest.At(FarPointer(r.ss, uint16_t(r.sp() - 4)), 4))
    {
        Store32(stack, FarPointer(r.cs, r.ip()));
        Registers::Low(r.esp, uint16_t(r.sp() - 4));
        r.cs = uint16_t(break_return >> 16);
        r.eip = break_return & 0xffff;
    }
    Interrupt(Breakpoint);
}

bool Kernel::Interrupt(unsigned number)
{
    constexpr unsigned SingleStep = 1, Breakpoint = 3; // the others that TOOLHELP tells are faults
    if ((number != SingleStep && number != Breakpoint) || !GiveToCatcher(number, 0, 0))
        InterruptUncaught(number);
    return true;
}

void Kernel::InterruptUncaught(unsigned number)
{
    if (HasHandler(number))
        EnterHandler(Vector(number));
    else
        DefaultInterrupt(number, guest.cpu.registers);
}

void Kernel::DefaultInterrupt(unsigned number, Registers &r)
{
    switch (number)
    {
    case 0x13:
        dos.BiosDisk(r);
        break;
    case 0x20:
        Exit(0);
    case 0x21:
        DosCall(r);
        break;
    case 0x25: // reads and writes sectors
    case 0x26:
        Registers::Low(r.eax, dos.Sectors(r, number == 0x26));
        r.eflags = r.ax() ? r.eflags | Registers::Carry : r.eflags & ~Registers::Carry;
        // Unlike all others, these leave the flags on the stack.
        Registers::Low(r.esp, uint16_t(r.sp() - 2));
        if (uint8_t *const flags = guest.At(FarPointer(r.ss, r.sp()), 2))
            Store16(flags, r.eflags & 0xffff);
        break;
    case 0x2f:
        if (r.ax() >> 8 == 0x15)
            drivers->cd_rom.Interrupt(r);
        else if (r.ax() == 0x1000) // is SHARE there? In Enhanced mode Windows says so in any case.
            r.eax |= enhanced ? 0xffu : 0;
        else if (r.ax() == 0x4b20) // where USER writes the name of a program that is to run while Windows is down
        {
            Registers::Low(r.eax, 0);
            Registers::Low(r.edx, uint16_t(InBetween >> 4));
            Registers::Low(r.ecx, InBetween & 15);
        }
        else
            ModeCall(r);
        break;
    case 0x31:
        DpmiCall(r);
        break;
    default: // INT 3Dh, a lone FWAIT, needs nothing either.
        break;
    }
}

std::string Kernel::ProgramInBetween() const
{
    constexpr unsigned Tail = 0x80, MostTail = 0x7e;
    const auto *const at = reinterpret_cast<const char *>(guest.memory.At(InBetween));
    const std::string name(at, strnlen(at, Tail));
    return name + (at[Tail] ? " " : "") + std::string(at + Tail + 1, std::min<size_t>(uint8_t(at[Tail]), MostTail));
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
    if (trace)
        TraceDos(r, true);
    ServeDos(r, tell);
    if (trace)
        TraceDos(r, false);
}

void Kernel::ServeDos(Registers &r, bool tell)
{
    const uint16_t ax = r.ax();
    guest.cpu.interrupts_enabled = true; // DOS leaves them on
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
        // Programs ask so for what others add to DOS, such as a network.
        const std::string function = "INT 21h (DOS) function " + Hex(ax);
        if (Dos::HasFunction(ax >> 8))
            ReportMissingFunction(function);
        else
            ReportMissingFunction(function, "MS-DOS has no such one either, so the program got the same answer as there: nothing is there (AL = 0)");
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
