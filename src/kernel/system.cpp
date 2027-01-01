// SPDX-License-Identifier: GPL-2.0-or-later
// KERNEL's functions about the system: versions, directories, drives, errors,
// and the way into DOS.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include "cpu/bytes.h"
#include "cpu/native_cpu.h"
#include "dos/files.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"
#include "kernel/task.h"

namespace neo3x
{

namespace
{

// GetWinFlags: protected mode, 486, Standard mode, coprocessor
constexpr uint16_t WindowsFlags = 0x0419;

Registers &Caller(Kernel &kernel) { return kernel.guest.cpu.registers; }

// The version of DOS is in DX.
uint32_t GetVersion(Kernel &) { return 0x05000000 | (Kernel::WindowsVersion & 0xff) << 8 | Kernel::WindowsVersion >> 8; }
uint32_t GetWinFlags(Kernel &) { return WindowsFlags; }

uint32_t GetDosEnvironment(Kernel &kernel)
{
    return FarPointer(kernel.current ? Load16(kernel.Prefix(*kernel.current) + psp::Environment) : kernel.environment, 0);
}

// The length, or, when there is no room, how much is needed
uint16_t WriteDirectory(const Kernel &kernel, std::string_view directory, uint32_t buffer, uint16_t room)
{
    if (room <= directory.size())
        return uint16_t(directory.size() + 1);
    return kernel.guest.WriteString(buffer, directory, room);
}
uint16_t GetWindowsDirectory(Kernel &kernel, uint32_t buffer, uint16_t room)
{
    return WriteDirectory(kernel, Kernel::WindowsDirectory, buffer, room);
}
uint16_t GetSystemDirectory(Kernel &kernel, uint32_t buffer, uint16_t room)
{
    return WriteDirectory(kernel, Kernel::SystemDirectory, buffer, room);
}

uint16_t GetDriveType(Kernel &kernel, uint16_t drive) { return uint16_t(kernel.dos.files.KindOf(drive)); }
// The hard disk, unless the drive that is asked for has to be it
uint16_t GetTempDrive(Kernel &, uint16_t drive)
{
    constexpr unsigned ThisOne = 0x80;
    return uint16_t(':' << 8 | (drive & ThisOne ? drive & 0x7f : 'C'));
}

uint16_t SetHandleCount(Kernel &kernel, uint16_t count)
{
    auto &handles = kernel.dos.current->handles;
    handles.resize(std::max<size_t>(handles.size(), std::min<unsigned>(count, 255)));
    return uint16_t(handles.size());
}

void Dos3Call(Kernel &kernel) { kernel.DosCall(Caller(kernel)); }
void NoHookDosCall(Kernel &kernel) { kernel.DosCall(Caller(kernel), false); }

// The program's block for NetBIOS is at ES:BX. Without a network nobody looks at it.
void NetBiosCall(Kernel &kernel)
{
    constexpr unsigned NetBios = 0x5c;
    kernel.Interrupt(NetBios);
}

void DebugBreak(Kernel &kernel) { kernel.DebugBreak(); }

// Only did something in real mode.
uint16_t SwapRecording(Kernel &, uint16_t start) { return start; }

// --- Errors

void FatalExit(Kernel &kernel, uint16_t code)
{
    kernel.Report(kernel.CallerPlace() + " ended itself: it called FatalExit with the code " + std::to_string(code));
    kernel.ShowErrorBox(kernel.guest.cpu.registers, "Application requested abnormal termination", Kernel::ErrorTitle);
    kernel.Exit(0xff);
}

void FatalAppExit(Kernel &kernel, uint16_t, uint32_t text)
{
    std::string message;
    kernel.guest.ReadString(text, message);
    kernel.Report(kernel.ProgramName() + " ended itself with this message: " + message);
    kernel.ShowErrorBox(kernel.guest.cpu.registers, message, Kernel::ErrorTitle);
    kernel.Exit(0xff);
}

// Where imports of functions that do not exist lead
void UndefinedFunction(Kernel &kernel)
{
    const bool only_exit = kernel.InExitFunction();
    kernel.Report((only_exit ? "the exit function (WEP) at " : "") + kernel.CallerPlace() +
                  " was ended: it called a function that was missing when it was loaded");
    if (only_exit)
        throw Kernel::ExitFunctionFailed{};
    kernel.ShowErrorBox(kernel.guest.cpu.registers, "Call to Undefined Dynalink", Kernel::ErrorTitle);
    kernel.Exit(0xff);
}

void OutputDebugString(Kernel &kernel, uint32_t text)
{
    std::string message;
    kernel.Notify(Kernel::Notice::Text, text);
    if (kernel.guest.ReadString(text, message))
        kernel.Report(kernel.ProgramName() + " says: " + message);
}

// The debugging KERNEL shows these. Ours, like the ordinary one, only tells who
// wants to know.
void LogError(Kernel &kernel, uint16_t error, uint32_t information) { kernel.NotifyError(error, information); }
void LogParamError(Kernel &kernel, uint16_t error, uint32_t function, uint32_t value)
{
    kernel.NotifyBadParameter(error, function, value);
}

// A function that found a bad argument calls this, with the error in BX. If it
// is no mere warning (bit 15), the function ends here: it goes on at the
// address it left below BP, with its caller's BP, and returns 0 in every
// register that can hold a result.
void HandleParamError(Kernel &kernel)
{
    Registers &r = Caller(kernel);
    if (r.bx() & 0x8000)
        return;
    kernel.ReportBadArgument(r.bx(), FarPointer(r.cx(), r.ax()));
    const auto bp = uint16_t(r.ebp);
    const uint8_t *frame = kernel.guest.At(FarPointer(r.ss, uint16_t(bp - 2)), 4);
    if (!frame)
        return;
    r.eip = Load16(frame);
    Registers::Low(r.ebp, uint16_t(Load16(frame + 2) & ~1)); // the mark for a frame of a far call goes
    Registers::Low(r.esp, uint16_t(bp + 2));
    Registers::Low(r.eax, 0);
    Registers::Low(r.ecx, 0);
    Registers::Low(r.edx, 0);
    r.es = 0;
}

uint32_t GetAppCompatFlags(Kernel &, uint16_t) { return 0; }
uint32_t GetCurPid(Kernel &, uint32_t) { return 0; }
uint16_t IsWinOldApTask(Kernel &, uint16_t) { return 0; } // there are no DOS programs

// Where a byte says whether a disk error is being shown: never here.
uint32_t GetLpErrMode(Kernel &kernel) { return kernel.ErrorModeByte(); }

// Functions that do nothing in the ordinary KERNEL of Standard mode, by what
// they get and return
void Nothing(Kernel &) {}
void NothingWord(Kernel &, uint16_t) {}
void NothingLong(Kernel &, uint32_t) {}
void NothingLongWord(Kernel &, uint32_t, uint16_t) {}
uint16_t No(Kernel &) { return 0; }
uint16_t NoLong(Kernel &, uint32_t) { return 0; }
uint16_t NoLongWord(Kernel &, uint32_t, uint16_t) { return 0; }
uint32_t NoneWord(Kernel &, uint16_t) { return 0; }
uint32_t NoneLong(Kernel &, uint32_t) { return 0; }

} // namespace

void AddSystemFunctions(Exports &table)
{
    table.AddConstant(178, "__WINFLAGS", WindowsFlags);
    table.Add(1, "FATALEXIT", FatalExit);
    table.Add(3, "GETVERSION", GetVersion);
    table.Add(41, "ENABLEDOS", Nothing);
    table.Add(42, "DISABLEDOS", Nothing);
    table.Add(92, "GETTEMPDRIVE", GetTempDrive);
    table.Add(98, "GETLASTDISKCHANGE", No);
    table.Add(99, "GETLPERRMODE", GetLpErrMode);
    table.Add(100, "VALIDATECODESEGMENTS", Nothing);
    table.Add(101, "NOHOOKDOSCALL", NoHookDosCall);
    table.Add(102, "DOS3CALL", Dos3Call);
    table.Add(103, "NETBIOSCALL", NetBiosCall);
    table.Add(115, "OUTPUTDEBUGSTRING", OutputDebugString);
    table.Add(120, "UNDEFDYNLINK", UndefinedFunction);
    table.Add(124, "ENABLEKERNEL", Nothing);
    table.Add(126, "MEMORYFREED", NoneWord);
    table.Add(131, "GETDOSENVIRONMENT", GetDosEnvironment);
    table.Add(132, "GETWINFLAGS", GetWinFlags);
    table.Add(134, "GETWINDOWSDIRECTORY", GetWindowsDirectory);
    table.Add(135, "GETSYSTEMDIRECTORY", GetSystemDirectory);
    table.Add(136, "GETDRIVETYPE", GetDriveType);
    table.Add(137, "FATALAPPEXIT", FatalAppExit);
    table.Add(156, "LIMITEMSPAGES", NoneLong);
    table.Add(157, "GETCURPID", GetCurPid);
    table.Add(158, "ISWINOLDAPTASK", IsWinOldApTask);
    table.Add(165, "A20PROC", NothingWord);
    table.Add(199, "SETHANDLECOUNT", SetHandleCount);
    table.Add(200, "VALIDATEFREESPACES", Nothing);
    table.Add(201, "REPLACEINST", NothingLongWord);
    table.Add(203, "DEBUGBREAK", DebugBreak);
    table.Add(204, "SWAPRECORDING", SwapRecording);
    table.Add(319, "FLUSHCACHEDFILEHANDLE", NothingWord);
    table.Add(323, "ISROMMODULE", NoLongWord);
    table.Add(324, "LOGERROR", LogError);
    table.Add(325, "LOGPARAMERROR", LogParamError);
    table.Add(326, "ISROMFILE", NoLongWord);
    table.Add(327, "K327", HandleParamError);
    table.Add(339, "DIAGQUERY", No);
    table.Add(340, "DIAGOUTPUT", NothingLong);
    table.Add(351, "BUNNY_351", Nothing);
    table.Add(354, "GETAPPCOMPATFLAGS", GetAppCompatFlags);
    table.Add(355, "GETWINDEBUGINFO", NoLongWord);
    table.Add(356, "SETWINDEBUGINFO", NoLong);
}

} // namespace neo3x
