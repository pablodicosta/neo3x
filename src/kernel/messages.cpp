// SPDX-License-Identifier: GPL-2.0-or-later
// What neo3x says when something goes wrong: what happened in words, in which
// file and where, and what is missing. Codes and registers come after that.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "cpu/native_cpu.h"
#include "dos/files.h"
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

void Kernel::ReportMissingFunction(const std::string &function) const
{
    Report(CallerPlace() + " called " + function + ", which neo3x does not have; the program got an error back");
}

void Kernel::TraceCall(const std::string &module, const Export &function, const Call &call) const
{
    const Registers &r = guest.cpu.registers;
    std::string arguments;
    for (unsigned at = function.argument_bytes; at; at -= 2)
        arguments += " " + Hex(call.Word(at - 2)).substr(0, 4);
    std::fprintf(stderr, "%s: %s.%s%s\n", PlaceOf(r.cs, r.ip()).c_str(), module.c_str(), function.name.c_str(), arguments.c_str());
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

void Kernel::ReportFault(const Event &event) const
{
    const Registers &r = guest.cpu.registers;
    std::string text = ProgramName() + " was ended: " + WhatHappened(event, guest.At(FarPointer(r.cs, r.ip()), 1));
    if (event.kind == Event::NotPresent && !load_failure.empty())
        text += ": " + load_failure;
    Report(text + NextLine + "in " + PlaceOf(r.cs, r.ip()) + NextLine + guest.Describe(event));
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
    if (full[0] != 'C')
        return std::string("there is no drive ") + full[0] + ":, only C:";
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

std::string Kernel::WhyLibraryMissing(const std::string &name) const
{
    if (std::find(std::begin(WindowsParts), std::end(WindowsParts), name) != std::end(WindowsParts))
        return "it needs " + name + ", a part of Windows that was not started, because of --kernel-only";
    return "it needs the library " + name + ".DLL, which is not in " + SearchedFolders();
}

std::string Kernel::SearchedFolders() const
{
    std::string text;
    for (const std::string &folder : SearchFolders())
        text += (text.empty() ? "" : " or ") + folder;
    return text;
}

} // namespace neo3x
