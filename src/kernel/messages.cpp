// SPDX-License-Identifier: GPL-2.0-or-later
// What neo3x says when something goes wrong: what happened in words, in which
// file and where, and what is missing. Codes and registers come after that.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "cpu/instruction.h"
#include "cpu/native_cpu.h"
#include "dos/disk.h"
#include "dos/files.h"
#include "drivers/drivers.h"
#include "kernel/call_log.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

constexpr const char *NextLine = "\n       "; // below the text after "neo3x: "

// The parts of Windows that a program can import from without a file
// NAME.DLL, because Windows starts them before any program.
constexpr std::string_view WindowsParts[] = {"USER", "GDI"};
bool IsWindowsPart(std::string_view name) { return std::find(std::begin(WindowsParts), std::end(WindowsParts), name) != std::end(WindowsParts); }

// IN, OUT, INS and OUTS
bool UsesPort(uint8_t opcode)
{
    return (opcode >= 0x6c && opcode <= 0x6f) || (opcode >= 0xe4 && opcode <= 0xe7) || (opcode >= 0xec && opcode <= 0xef);
}

// "it ..."
std::string WhatHappened(const Event &event, const uint8_t *code)
{
    if (event.kind == Event::NotPresent)
        return "it used segment " + Hex(event.selector) + ", which cannot be loaded";
    if (event.kind == Event::HostError)
        return "neo3x cannot run its code";
    if (event.kind != Event::Exception)
        return "it stopped for no known reason";
    switch (event.number)
    {
    case 0:
        return "it divided by zero, or the result was too large";
    case 1:
    case 3:
        return "it reached a breakpoint";
    case 4:
        return "a calculation overflowed";
    case 5:
        return "an index was out of its bounds";
    case 6:
        return "it reached something that is not an instruction";
    case 12:
        return "it used memory outside its stack, or the stack is full (stack fault)";
    case 13:
        if (event.error)
            return "it used the selector " + Hex(event.error) + ", which does not exist (general protection fault)";
        if (code && UsesPort(*code))
            return "it used a hardware port, and neo3x has none (general protection fault)";
        return "it used an address outside a segment, a null pointer, or wrote to code (general protection fault)";
    case 14:
        return "it used an address that is not in memory (page fault)";
    case 16:
        return "a floating-point calculation failed";
    default:
        return "the processor refused an instruction";
    }
}

// As the original's box says it
const char *FaultName(const Event &event)
{
    if (event.kind == Event::NotPresent)
        return "a Segment Load Failure";
    switch (event.number)
    {
    case 6:
        return "an Illegal Instruction";
    case 12:
        return "a Stack Fault";
    default:
        return "a General Protection Fault";
    }
}

} // namespace

std::string Hex(unsigned value)
{
    char text[12];
    std::snprintf(text, sizeof text, "%04Xh", value);
    return text;
}

void Kernel::Report(const std::string &text) const { std::fprintf(stderr, "neo3x: %s\n", text.c_str()); }

std::string Kernel::ProgramName() const { return current && current != first_task.get() ? current->module->name : "Windows"; }

std::string Kernel::PlaceOf(uint16_t code_selector, uint16_t offset) const
{
    const Module *module = ModuleOf(code_selector);
    if (!module)
        return "code of no module, at " + Hex(code_selector) + ":" + Hex(offset);
    const unsigned number = SegmentNumber(*module, code_selector);
    return std::string(module->FileName()) + ", segment " + (number ? std::to_string(number) : "unknown") + " at " +
           Hex(offset);
}

std::string Kernel::CallerPlace() const
{
    const Registers &r = guest.cpu.registers;
    return ProgramName() + " (" + PlaceOf(r.cs, r.ip()) + ")";
}

// Functions of Windows code keep the BP of their caller below their return
// address: with bit 0 set when that is a far one (docs/KERNEL.md).
std::string Kernel::Callers() const
{
    constexpr unsigned Most = 16;
    const Registers &r = guest.cpu.registers;
    std::string text;
    uint16_t selector = r.cs, frame = uint16_t(r.ebp);
    for (unsigned i = 0; i < Most; ++i)
    {
        const uint8_t *const at = guest.At(FarPointer(r.ss, frame), 6);
        if (!at || Load16(at) <= frame)
            break;
        if (Load16(at) & 1)
            selector = Load16(at + 4);
        if (!ModuleOf(selector))
            break;
        text += NextLine + ("called from " + PlaceOf(selector, Load16(at + 2)));
        frame = Load16(at) & ~1u;
    }
    return text;
}

void Kernel::ReportMissingFunction(const std::string &function, const std::string &outcome) const
{
    Report(CallerPlace() + " called " + function + ", which neo3x does not have; " + outcome);
}

std::string Kernel::TextOf(const CallLog::Record &call) const
{
    std::string text = PlaceOf(call.cs, call.ip) + ": " + *call.module + "." + call.function->name;
    for (unsigned i = 0; i < call.function->argument_bytes / 2u; ++i)
        text += " " + Hex(call.arguments[i]).substr(0, 4);
    return text;
}

void Kernel::TraceCall(const CallLog::Record &call) const { std::fprintf(stderr, "%s\n", TextOf(call).c_str()); }

void Kernel::TraceForeignCall(const std::string &function) const
{
    constexpr unsigned Shown = 8;
    const Registers &r = guest.cpu.registers;
    std::string words;
    for (unsigned i = Shown; i-- > 0;)
        if (const uint8_t *const at = guest.At(FarPointer(r.ss, uint16_t(r.sp() + i * 2)), 2))
            words.append(" ").append(Hex(Load16(at)), 0, 4);
    // How many of them are its arguments, only the function knows.
    std::fprintf(stderr, "%s: %s, the last of these are its arguments:%s\n", PlaceOf(r.cs, r.ip()).c_str(), function.c_str(), words.c_str());
    // Often a program that gives up: how did it come to that?
    if (function.starts_with("USER.MESSAGEBOX "))
        std::fprintf(stderr, "%s\n", Callers().c_str());
}

void Kernel::TraceDos(const Registers &r, bool before) const
{
    // These get the name of a file at DS:DX.
    static constexpr std::string_view with_names = "\x39\x3a\x3b\x3c\x3d\x41\x43\x4b\x4e\x56\x5a\x5b";
    std::string text = before ? PlaceOf(guest.cpu.registers.cs, guest.cpu.registers.ip()) + ": INT 21h" : "    INT 21h:";
    char values[80];
    std::snprintf(values, sizeof values, " AX=%04X BX=%04X CX=%04X DX=%04X DS=%04X ES=%04X", r.ax(), r.bx(), r.cx(), r.dx(), r.ds, r.es);
    text += values;
    std::string name;
    if (before && with_names.find(char(r.ax() >> 8)) != std::string_view::npos && guest.ReadString(FarPointer(r.ds, r.dx()), name))
        text += " \"" + name + "\"";
    std::fprintf(stderr, "%s%s\n", text.c_str(), !before && r.eflags & Registers::Carry ? " carry (an error)" : "");
}

void Kernel::ReportWithCalls(const std::string &text) const
{
    std::string all = text;
    if (!trace)
    {
        all += std::string(NextLine) + "The last calls of KERNEL and the drivers before that:";
        calls.ForEach([&](const CallLog::Record &call) {
            all += std::string(NextLine) + "  " + TextOf(call) +
                   (call.returned ? " -> AX=" + Hex(call.ax).substr(0, 4) + " DX=" + Hex(call.dx).substr(0, 4) : " (has not returned)");
        });
        all += std::string(NextLine) + "With --trace, neo3x shows every call, also those of USER and GDI.";
    }
    Report(all);
}

// A module's functions call each other before one of them finds the mistake. So
// this goes up the stack to where another module called this one: the four bytes
// in front of a return address is the target of its far call.
Kernel::OutsideCall Kernel::CallInto(const Module &module, uint16_t stack_offset) const
{
    constexpr unsigned FarCall = 0x9a, CallSize = 5, Words = 64;
    for (unsigned i = 0; i < Words; ++i)
    {
        const uint8_t *const at = guest.At(FarPointer(guest.cpu.registers.ss, uint16_t(stack_offset + i * 2)), 4);
        if (!at)
            break;
        const uint16_t offset = Load16(at), selector = Load16(at + 2);
        const Module *const from = ModuleOf(selector);
        const uint8_t *const code = from && from != &module && offset >= CallSize
                                        ? guest.At(FarPointer(selector, uint16_t(offset - CallSize)), CallSize)
                                        : nullptr;
        if (!code || code[0] != FarCall)
            continue;
        uint32_t target = Load32(code + 1);
        for (const auto &[function, stub] : traced_functions)
            if (stub == target)
                target = function;
        if (ModuleOf(Selector(target)) == &module)
            return {FarPointer(selector, offset), target};
    }
    return {};
}

void Kernel::ReportDamage(uint16_t data_segment, const std::string &what, unsigned place)
{
    if (!damaged.insert({data_segment, what}).second)
        return;
    const Module *const module = ModuleOf(data_segment);
    ReportWithCalls("the " + what + " in segment " + Hex(data_segment) + (module ? " of " + std::string(module->FileName()) : "") +
                    " is damaged: something wrote over it at " + Hex(place) + "; KERNEL leaves out what comes after that" +
                    NextLine + "found when " + CallerPlace() +
                    " called KERNEL");
}

void Kernel::ReportBadArgument(uint16_t error, uint32_t value)
{
    // As Windows ends, it still sends messages to windows that are gone.
    if (user && !drivers->timers.enabled)
        return;
    // The errors for LogParamError in the SDK's windows.h
    static constexpr struct
    {
        unsigned error;
        const char *what;
    } errors[] = {{1, "value"}, {2, "flags"}, {3, "index"}, {4, "value"}, {5, "flags"}, {6, "index"}, {7, "pointer"},
                  {8, "function pointer"}, {9, "selector"}, {0x0a, "string pointer"}, {0x0b, "handle"}, {0x20, "instance handle"},
                  {0x21, "module handle"}, {0x22, "global memory handle"}, {0x23, "local memory handle"}, {0x24, "atom"},
                  {0x25, "file handle"}, {0x40, "window handle"}, {0x41, "menu handle"}, {0x42, "cursor handle"},
                  {0x43, "icon handle"}, {0x44, "handle for DeferWindowPos"}, {0x45, "communications port"},
                  {0x46, "driver handle"}, {0x60, "coordinates"}, {0x61, "GDI object"}, {0x62, "device context"}, {0x63, "pen"},
                  {0x64, "font"}, {0x65, "brush"}, {0x66, "bitmap"}, {0x67, "region"}, {0x68, "palette"}, {0x69, "metafile"}};
    constexpr unsigned NumberMask = 0xfff, SizeMask = 0x3000, OneWord = 0x2000;
    // The function's own frame: where it goes on, BP, and the address that called it
    const Registers &r = guest.cpu.registers;
    const uint8_t *const frame = guest.At(FarPointer(r.ss, uint16_t(r.ebp - 2)), 8);
    const Module *const module = ModuleOf(r.cs);
    if (!frame || !module)
        return;
    OutsideCall call = CallInto(*module, uint16_t(r.ebp + 2));
    if (!call.from)
        call = {ModuleOf(Load16(frame + 6)) ? Load32(frame + 4) : FarPointer(r.cs, r.ip()), FarPointer(r.cs, Load16(frame))};
    if (!reported_arguments.insert({call.from, error}).second)
        return;
    const auto *const known = std::find_if(std::begin(errors), std::end(errors), [&](const auto &one) { return one.error == (error & NumberMask); });
    Report(ProgramName() + " called " + FunctionAt(Selector(call.function), uint16_t(call.function)) + " with a bad " +
           (known == std::end(errors) ? "argument (error " + Hex(error) + ")" : known->what) + ", " +
           ((error & SizeMask) == OneWord ? Hex(value & 0xffff)
                                          : Hex(value >> 16).substr(0, 4) + ":" + Hex(value & 0xffff).substr(0, 4)) +
           "; the function did nothing" + NextLine + "in " + PlaceOf(Selector(call.from), uint16_t(call.from)));
}

void Kernel::TraceResult(const std::string &module, const Export &function) const
{
    const Registers &r = guest.cpu.registers;
    std::fprintf(stderr, "    %s.%s: AX=%04X DX=%04X\n", module.c_str(), function.name.c_str(), r.ax(), r.dx());
}

void Kernel::ReportNotLoaded(const std::string &name) const
{
    Report(ProgramName() + " could not load " + name + ": " + load_failure);
}

bool Kernel::ShowFault(const Event &event)
{
    constexpr uint16_t NoFaultBox = 2;
    constexpr unsigned StackFault = 12, GeneralProtection = 13;
    Registers &r = guest.cpu.registers;
    const std::string program = ProgramName(), place = PlaceOf(r.cs, r.ip());
    const auto code = CodeAt(r.cs, r.ip());
    std::string what = WhatHappened(event, code.data());
    if (event.kind == Event::NotPresent && !load_failure.empty())
        what += ": " + load_failure;
    what += NextLine + ("in " + place) + Callers() + NextLine + guest.Describe(event);
    if (InExitFunction())
    {
        ReportWithCalls("the exit function (WEP) of " + std::string(exit_function.module->FileName()) + " made a mistake and was ended: " + what);
        throw ExitFunctionFailed{};
    }
    Registers entry = r;
    UseFaultStack(entry);
    const bool of_memory = event.kind == Event::Exception && (event.number == StackFault || event.number == GeneralProtection);
    // Dr. Watson asks this himself; KRNL386 knows him by his name too.
    const bool may_ask = of_memory && user && !FindModule("DRWATSON");
    if (const unsigned length = may_ask ? SkippableLength(code) : 0)
    {
        ReportWithCalls(program + " made a mistake: " + what);
        if (ShowErrorBox(entry,
                         "An error has occurred in your application.\nIf you choose Ignore, you should save your work in a new "
                         "file.\nIf you choose Close, your application will terminate.",
                         program, Buttons::CloseOrIgnore))
        {
            Report(program + " goes on after its mistake in " + place + ", because \"Ignore\" was chosen");
            r.eip = uint16_t(r.ip() + length);
            return true;
        }
        Report(program + " was ended because of its mistake in " + place);
    }
    else
        ReportWithCalls(program + " was ended: " + what);
    if (!ErrorModeHas(NoFaultBox) && !(event.kind == Event::Exception && event.number == 0))
    {
        const Module *const module = ModuleOf(r.cs);
        const unsigned segment = module ? SegmentNumber(*module, r.cs) : r.cs;
        ShowErrorBox(entry,
                     program + " caused " + FaultName(event) + " in\nmodule " + (module ? std::string(module->FileName()) : "<unknown>") +
                         " at " + Hex(segment).substr(0, 4) + ":" + Hex(r.ip()).substr(0, 4) + ".\n\nChoose close. " + program +
                         " will close.",
                     ErrorTitle);
    }
    return false;
}

std::string Kernel::EveryTaskWaits() const
{
    std::string names;
    for (const Task *task : tasks)
        names += (names.empty() ? "" : ", ") + task->module->name;
    return "every task waits for an event (" + names +
           "), and nothing can send one: no timer runs, and " +
           (drivers->keyboard.Enabled() || drivers->mouse.Enabled()
                ? "there is no more input from the keyboard and the mouse"
                : "no program asked for the keyboard or the mouse");
}

std::string Kernel::WhyNotFound(std::string_view name, DosError error) const
{
    DosError invalid = NoError;
    const std::string full = dos.FullPathOf(name, invalid);
    if (invalid)
        return "\"" + std::string(name) + "\" is not a name that a DOS file can have";
    if (const auto drive = unsigned(full[0] - 'A'); dos.files.KindOf(drive) == Files::Kind::None)
        return std::string("there is no drive ") + full[0] + ": (neo3x gets more with --floppy, --cd and --drive)";
    else if (std::shared_ptr<Disk> disk; dos.files.DiskIn(drive, disk))
        return std::string("there is no disk in drive ") + full[0] + ":";
    if (dos.files.IsDirectory(full))
        return full + " is a folder";
    std::filesystem::path host;
    dos.files.Locate(full, host);
    const std::string on_linux = " (on Linux: " + host.string() + ")";
    if (error == PathNotFound)
        return "a folder in " + full + " does not exist" + on_linux;
    const bool searched = name.find_first_of("\\/:") == std::string_view::npos;
    return "there is no " + (full == name ? "such file" : "file " + full) + on_linux + (searched ? ", and none of that name in " + SearchedFolders() : "");
}

std::string Kernel::WhyLibraryMissing(const std::string &file) const
{
    const std::string name = file.substr(0, file.rfind('.'));
    if (IsWindowsPart(name))
        return "it needs " + name + ", a part of Windows that was not started, because of --kernel-only";
    return "it needs the library " + file + ", which is not in " + SearchedFolders();
}

// Each once, if there are several
std::string Kernel::ListMissing(const MissingLibraries &libraries) const
{
    std::string text;
    std::vector<std::string> listed;
    for (const auto &[file, importer] : libraries)
        if (!IsWindowsPart(file.substr(0, file.rfind('.'))) && std::find(listed.begin(), listed.end(), file) == listed.end())
        {
            text.append(NextLine).append("  ").append(file).append(", for ").append(importer);
            listed.push_back(file);
        }
    return listed.size() > 1 ? NextLine + std::to_string(listed.size()) + " libraries are missing:" + text : "";
}

std::string Kernel::SearchedFolders() const
{
    std::string text;
    for (const std::string &folder : SearchFolders())
        text += (text.empty() ? "" : " or ") + folder;
    return text;
}

} // namespace neo3x
