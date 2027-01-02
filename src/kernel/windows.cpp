// SPDX-License-Identifier: GPL-2.0-or-later
// The start of Windows on KERNEL and the drivers - its fonts, GDI, USER, and a
// program as its shell - and what KERNEL tells and asks USER from then on.
// docs/KERNEL.md, "What KERNEL calls in USER", has the measured order.
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "cpu/bytes.h"
#include "dos/disk.h"
#include "kernel/global_heap.h"
#include "kernel/kernel.h"
#include "kernel/module.h"
#include "kernel/profile.h"
#include "kernel/task.h"

namespace neo3x
{

namespace
{

// USER's functions by their numbers
constexpr unsigned ExitWindowsFunction = 7, UserSeeUserDo = 216, GetFreeSystemResources = 284, SignalProc = 314,
                   SysErrorBox = 320, UserYield = 332, IsUserIdle = 333,
                   FinalUserInit = 400;

// WIN.COM leaves blanks for the switches it took.
constexpr CommandLine ShellCommandLine = {4, ' ', ' ', ' ', ' '}, ShellCommandLineEnhanced = {3, ' ', ' ', ' '};

} // namespace

std::string Kernel::SystemSetting(const std::string &section, const std::string &key, const std::string &usual)
{
    const std::string value =
        Settings::Clean(settings->Value(settings->PathOf("SYSTEM.INI"), section, key).value_or(usual));
    return value.empty() ? usual : value;
}

// GDI and USER find a running task when they start, as with KRNL386. It has no
// name, and is not in the list of tasks.
bool Kernel::BecomeTask()
{
    GlobalHeap::Block *block = heap.Allocate(tdb::Size, GlobalHeap::ZeroInit, 0, true);
    if (!block)
        return false;
    block->owner = block->selector;
    first_task = std::make_unique<Task>();
    first_task->handle = block->selector;
    first_task->psp = kernel_psp;
    first_task->module = modules.front().get();
    uint8_t *const database = heap.Data(*block);
    Store16(database + tdb::Self, first_task->handle);
    Store16(database + tdb::Psp, kernel_psp);
    Store16(database + tdb::ExpectedVersion, WindowsVersion);
    std::memcpy(database + tdb::Mark, "TD", 2);
    current = first_task.get();
    return true;
}

bool Kernel::StartWindows(std::string &error)
{
    if (!BecomeTask())
    {
        error = "cannot start Windows: there is not enough memory";
        return false;
    }
    if (kernel_only)
        return true;
    const std::string system = std::string(SystemDirectory) + "\\";
    for (const std::string &file : {SystemSetting("boot", "fonts.fon", ""), SystemSetting("boot", "oemfonts.fon", ""), system + "GDI.EXE", system + "USER.EXE"})
    {
        if (file.empty())
            continue;
        Module *module = nullptr;
        std::vector<Module *> to_start;
        bool started = false;
        if (!Load(file, true, module, to_start))
            CallSafely([&] { started = Start(to_start); });
        if (!started)
        {
            error = "cannot start Windows, because of its part " + file + ": " + load_failure;
            return false;
        }
        if (module->name == "USER")
            user = module;
    }
    return true;
}

Task *Kernel::StartShell(const std::string &program, std::string &error)
{
    const std::string cannot = "cannot start " + program + ": ";
    Module *module = nullptr;
    std::vector<Module *> to_start;
    if (const uint16_t result = Load(program, false, module, to_start))
    {
        error = cannot + load_failure + " (Windows error " + std::to_string(result) + ")";
        return nullptr;
    }
    if (module->library)
    {
        error = cannot + "it is a library, which only programs can use";
        return nullptr;
    }
    bool started = false;
    CallSafely([&] { started = Start(to_start); });
    current = nullptr;
    heap.Free(*heap.Find(first_task->handle));
    first_task.reset();
    Task *first = started ? AddTask(*module, InstanceOf(*module), enhanced ? ShellCommandLineEnhanced : ShellCommandLine, 1, 0) : nullptr;
    if (!first)
        error = cannot + (started ? "there is not enough memory" : load_failure);
    return first;
}

void Kernel::StopWindows(const std::string &why)
{
    if (failure.empty())
        failure = why;
    ExitKernel(0);
}

uint32_t Kernel::UserFunction(unsigned ordinal) const { return user ? EntryPoint(*user, ordinal) : 0; }

uint16_t Kernel::CallUser(unsigned ordinal, std::initializer_list<uint16_t> arguments, uint16_t otherwise)
{
    const uint32_t function = UserFunction(ordinal);
    return function ? uint16_t(CallGuest(function, guest.cpu.registers, arguments)) : otherwise;
}

unsigned Kernel::FreeResources(ResourceHeap heap_of) { return CallUser(GetFreeSystemResources, {heap_of}, 100); }

uint16_t Kernel::FirstWindowClass()
{
    constexpr uint16_t FirstClass = 5;
    return CallUser(UserSeeUserDo, {FirstClass, 0, 0, 0});
}

void Kernel::TellUser(const Module &library, LibrarySignal signal)
{
    CallUser(SignalProc, {library.handle, signal, 0, 0, 0});
}

bool Kernel::ShowErrorBox(const Registers &entry, const std::string &text, const std::string &title, Buttons buttons)
{
    // Buttons on the left, in the middle and on the right; the result is the place
    enum : uint16_t
    {
        NoButton = 0,
        CancelButton = 2,
        RetryButton = 5,
        IgnoreButton = 7,
        CloseButton = 8,
        ForEnter = 0x8000,
        Right = 3,
    };
    struct Row
    {
        uint16_t left, middle, right;
    };
    const Row row = buttons == Buttons::Close           ? Row{NoButton, CloseButton | ForEnter, NoButton}
                    : buttons == Buttons::CloseOrIgnore ? Row{CloseButton | ForEnter, NoButton, IgnoreButton}
                                                        : Row{CancelButton | ForEnter, NoButton, RetryButton};
    const uint32_t function = UserFunction(SysErrorBox);
    if (!function)
        return false;
    const uint32_t title_at = Scratch(title + '\0' + text), text_at = title_at + uint32_t(title.size()) + 1;
    const auto place = uint16_t(CallGuest(
        function, entry, {Selector(text_at), uint16_t(text_at), Selector(title_at), uint16_t(title_at), row.left, row.middle, row.right}));
    unshown_error = {};
    if (!place && current && buttons != Buttons::CancelOrRetry)
        unshown_error = {current->handle, ProgramName(), text};
    return place == Right;
}

void Kernel::ShowErrorOf(uint16_t ended_task)
{
    const auto error = std::exchange(unshown_error, {});
    if (error.task != ended_task)
        return;
    // USER's box shows three lines of text, and nothing of a fourth.
    const std::string what = error.program + " ended while it was starting";
    if (error.text.find('\n') == std::string::npos)
        ShowErrorBox(guest.cpu.registers, what + ".\n\n" + error.text, ErrorTitle);
    else
        ShowErrorBox(guest.cpu.registers, error.text, what);
}

bool Kernel::ErrorModeHas(uint16_t flag) const { return current && Load16(Database(*current) + tdb::ErrorMode) & flag; }

void Kernel::ShowMissingFile(const std::string &name)
{
    constexpr uint16_t NoFileBox = 0x8000;
    if (!ErrorModeHas(NoFileBox))
        ShowErrorBox(guest.cpu.registers, "Cannot find " + name, "File Error");
}

bool Kernel::AskForDisk(unsigned drive, DosError error)
{
    constexpr uint16_t NoDiskBox = 1;
    if (ErrorModeHas(NoDiskBox))
        return false;
    uint8_t *const at_work = guest.At(ErrorModeByte(), 1);
    *at_work = 1;
    const std::string name(1, char('A' + drive));
    const bool again = ShowErrorBox(guest.cpu.registers, error == WriteProtected ? "Write-protected disk in drive " + name + "." : "Cannot read from drive " + name + ".",
                                    "System Error", Buttons::CancelOrRetry);
    *at_work = 0;
    return again;
}

void Kernel::TellUserOfFirstTask()
{
    if (user && !user_is_ready)
    {
        user_is_ready = true;
        CallUser(FinalUserInit, {});
    }
}

// USER is asked whether the PC may save power. neo3x waits without using the
// processor in any case, so the answer changes nothing.
void Kernel::TellUserIdle() { CallUser(IsUserIdle, {}); }

void Kernel::ExitThroughUser() { CallUser(ExitWindowsFunction, {0, 0, 0}); }

// USER's function answers messages that other tasks sent, and then yields.
void Kernel::YieldTask()
{
    if (current && UserFunction(UserYield) && Load16(Database(*current) + tdb::Queue))
        CallUser(UserYield, {});
    else
        Yield(false);
}

} // namespace neo3x
