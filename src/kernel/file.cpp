// SPDX-License-Identifier: GPL-2.0-or-later
// KERNEL's functions for files. They ask DOS as a program would, so that the
// function of FileCDR hears of the changes.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include "cpu/bytes.h"
#include "cpu/native_cpu.h"
#include "dos/disk.h"
#include "dos/files.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

constexpr uint16_t Failed = 0xffff;
constexpr unsigned MostNameLength = 260;

struct DosResult
{
    Registers registers;
    bool failed = false;
    uint16_t ax() const { return failed ? Failed : registers.ax(); }
};

DosResult AskDos(Kernel &kernel, uint16_t ax, uint16_t bx, uint16_t cx, uint16_t dx, uint16_t ds)
{
    DosResult result{kernel.guest.cpu.registers};
    Registers &r = result.registers;
    Registers::Low(r.eax, ax);
    Registers::Low(r.ebx, bx);
    Registers::Low(r.ecx, cx);
    Registers::Low(r.edx, dx);
    r.ds = ds;
    kernel.DosCall(r);
    result.failed = r.eflags & Registers::Carry;
    return result;
}

DosResult AskDos(Kernel &kernel, uint16_t ax, uint32_t name, uint16_t cx = 0)
{
    return AskDos(kernel, ax, 0, cx, uint16_t(name), uint16_t(name >> 16));
}

uint16_t LClose(Kernel &kernel, uint16_t file) { return AskDos(kernel, 0x3e00, file, 0, 0, 0).failed ? Failed : uint16_t(0); }
uint16_t LOpen(Kernel &kernel, uint32_t name, uint16_t mode)
{
    return AskDos(kernel, uint16_t(0x3d00 | (mode & 0xff)), name).ax();
}
uint16_t LCreate(Kernel &kernel, uint32_t name, uint16_t attributes) { return AskDos(kernel, 0x3c00, name, attributes).ax(); }
uint16_t LRead(Kernel &kernel, uint16_t file, uint32_t buffer, uint16_t count)
{
    return AskDos(kernel, 0x3f00, file, count, uint16_t(buffer), uint16_t(buffer >> 16)).ax();
}
uint16_t LWrite(Kernel &kernel, uint16_t file, uint32_t buffer, uint16_t count)
{
    return AskDos(kernel, 0x4000, file, count, uint16_t(buffer), uint16_t(buffer >> 16)).ax();
}
uint32_t LSeek(Kernel &kernel, uint16_t file, uint32_t distance, uint16_t origin)
{
    const DosResult result =
        AskDos(kernel, uint16_t(0x4200 | (origin & 0xff)), file, uint16_t(distance >> 16), uint16_t(distance), 0);
    return result.failed ? 0xffffffff : FarPointer(result.registers.dx(), result.registers.ax());
}
uint32_t HRead(Kernel &kernel, uint16_t file, uint32_t buffer, uint32_t count)
{
    uint32_t done = 0;
    return kernel.dos.WithDisk([&] { return kernel.dos.Read(file, buffer, count, done); }) ? 0xffffffff : done;
}
uint32_t HWrite(Kernel &kernel, uint16_t file, uint32_t buffer, uint32_t count)
{
    uint32_t done = 0;
    return kernel.dos.WithDisk([&] { return kernel.dos.Write(file, buffer, count, done); }) ? 0xffffffff : done;
}
uint16_t DeletePathname(Kernel &kernel, uint32_t name) { return AskDos(kernel, 0x4100, name).ax(); }

// --- OpenFile

// The structure it fills: its length, 1 for a hard disk, an error, the file's
// date and time, and the full path.
constexpr unsigned HardDisk = 1, ErrorCode = 2, FileDate = 4, FileClock = 6, Path = 8, PathRoom = 128;

enum Style : unsigned
{
    AccessAndSharing = 0x73,
    OnlyParse = 0x100,
    DeleteFile = 0x200,
    Verify = 0x400,
    Create = 0x1000,
    Prompt = 0x2000,
    Exists = 0x4000,
    Reopen = 0x8000,
};

uint16_t OpenFile(Kernel &kernel, uint32_t name, uint32_t structure, uint16_t style)
{
    const uint16_t selector = uint16_t(structure >> 16);
    if (!kernel.guest.At(structure, Path + PathRoom))
        return Failed;
    // An address for each use: the function of FileCDR may move the segment.
    const auto field = [&](unsigned offset) {
        return kernel.guest.At(FarPointer(selector, (structure & 0xffff) + offset), 2);
    };
    const auto fail = [&](uint16_t error) {
        Store16(field(ErrorCode), error);
        return Failed;
    };
    std::string text;
    if (!kernel.guest.ReadString(style & Reopen ? structure + Path : name, text, MostNameLength))
        return fail(FileNotFound);
    DosError error;
    std::string path = kernel.dos.FullPathOf(text, error);
    if (error)
        return fail(FileNotFound);
    if (!(style & (OnlyParse | Create)))
    {
        const std::string found = kernel.SearchFile(text, error);
        if (!error)
            path = found;
    }
    kernel.guest.WriteString(structure + Path, path, PathRoom);
    if (error)
    {
        if (style & Prompt)
            kernel.ShowMissingFile(path.substr(path.rfind('\\') + 1));
        return fail(error);
    }
    const auto succeed = [&](uint16_t result) {
        *field(0) = uint8_t(Path + path.size());
        *field(HardDisk) = kernel.dos.files.KindOf(unsigned(path[0] - 'A')) != Files::Kind::Floppy;
        Store16(field(ErrorCode), 0);
        return result;
    };
    if (style & OnlyParse)
        return succeed(0);
    const DosResult opened = style & Create ? AskDos(kernel, 0x3c00, kernel.Scratch(path))
                                            : AskDos(kernel, uint16_t(0x3d00 | (style & AccessAndSharing)), kernel.Scratch(path));
    constexpr uint16_t FirstFile = 5; // the lower ones are always open
    if (opened.failed && style & Exists && kernel.IsReplaced(path))
        return succeed(FirstFile);
    if (opened.failed)
        return fail(opened.registers.ax());
    const uint16_t file = opened.registers.ax();
    const Registers time = AskDos(kernel, 0x5700, file, 0, 0, 0).registers;
    if (style & Verify && style & Reopen && (Load16(field(FileDate)) != time.dx() || Load16(field(FileClock)) != time.cx()))
    {
        LClose(kernel, file);
        return fail(FileNotFound);
    }
    Store16(field(FileDate), time.dx());
    Store16(field(FileClock), time.cx());
    if (style & (Exists | DeleteFile))
        LClose(kernel, file);
    if (style & DeleteFile)
        AskDos(kernel, 0x4100, kernel.Scratch(path));
    return succeed(file);
}

// "C:\WINDOWS\TEMP\~abc12AB.TMP": the first three letters of the prefix and a
// number; without a number it takes one that is free, and makes the file.
uint16_t GetTempFileName(Kernel &kernel, uint16_t drive, uint32_t prefix, uint16_t number, uint32_t buffer)
{
    constexpr unsigned ForceDrive = 0x80;
    std::string letters;
    kernel.guest.ReadString(prefix, letters, 4);
    letters.resize(std::min<size_t>(letters.size(), 3));
    const std::string windows = std::string(Kernel::WindowsDirectory) + "\\", temporary = windows + "TEMP";
    const std::string place = drive & ForceDrive ? std::string(1, char(drive & 0x7f)) + ":"
                              : kernel.dos.files.IsDirectory(temporary) ? temporary + "\\"
                                                                        : windows;
    const auto name = [&](uint16_t with) {
        char digits[5];
        std::snprintf(digits, sizeof digits, "%04X", with);
        return place + "~" + letters + digits + ".TMP";
    };
    uint16_t chosen = number;
    if (!number)
    {
        chosen = uint16_t(std::time(nullptr));
        for (unsigned tries = 0; tries < 0x10000; ++tries, ++chosen)
        {
            if (!chosen)
                continue;
            const DosResult made = AskDos(kernel, 0x5b00, kernel.Scratch(name(chosen)));
            if (made.failed && made.registers.ax() == FileExists)
                continue;
            if (!made.failed)
                LClose(kernel, made.registers.ax());
            break;
        }
    }
    kernel.guest.WriteString(buffer, name(chosen), MostNameLength);
    return chosen;
}

// One function for the whole system hears of changed files: 0 removes it, -1
// asks for it. Another task's stays.
uint32_t FileCdr(Kernel &kernel, uint32_t function)
{
    if (function == 0xffffffff)
        return kernel.file_change_function;
    const uint16_t task = kernel.current ? kernel.current->handle : uint16_t(0);
    if (kernel.file_change_function && kernel.file_change_task != task)
        return 0;
    kernel.file_change_function = function;
    kernel.file_change_task = task;
    return 1;
}

} // namespace

void AddFileFunctions(Exports &table)
{
    table.Add(74, "OPENFILE", OpenFile);
    table.Add(75, "OPENPATHNAME", LOpen);
    table.Add(76, "DELETEPATHNAME", DeletePathname);
    table.Add(81, "_LCLOSE", LClose);
    table.Add(82, "_LREAD", LRead);
    table.Add(83, "_LCREAT", LCreate);
    table.Add(84, "_LLSEEK", LSeek);
    table.Add(85, "_LOPEN", LOpen);
    table.Add(86, "_LWRITE", LWrite);
    table.Add(97, "GETTEMPFILENAME", GetTempFileName);
    table.Add(130, "FILECDR", FileCdr);
    table.Add(349, "_HREAD", HRead);
    table.Add(350, "_HWRITE", HWrite);
}

} // namespace neo3x
