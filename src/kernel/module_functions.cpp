// SPDX-License-Identifier: GPL-2.0-or-later
// KERNEL's functions for modules: loading, starting programs, finding modules
// and their functions.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <vector>
#include "cpu/bytes.h"
#include "dos/disk.h"
#include "kernel/exports.h"
#include "kernel/global_heap.h"
#include "kernel/kernel.h"
#include "kernel/module.h"
#include "kernel/task.h"

namespace neo3x
{

namespace
{

constexpr unsigned MostNameLength = 260;
constexpr uint32_t LibraryOnly = 0xffffffff; // LoadModule's second argument

// A name, or a handle in its place.
Module *ByNameOrHandle(const Kernel &kernel, uint32_t name)
{
    if (!(name >> 16))
        return kernel.ModuleBehind(uint16_t(name));
    std::string text;
    if (!kernel.guest.ReadString(name, text, MostNameLength))
        return nullptr;
    Module *module = kernel.FindModule(text);
    return module ? module : kernel.FindFile(text);
}

uint16_t UsageOf(const Kernel &kernel, const Module &module)
{
    return Load16(kernel.Table(module) + table::Usage);
}

uint16_t LoadLibraryNamed(Kernel &kernel, const std::string &name)
{
    Module *module = nullptr;
    std::vector<Module *> to_start;
    if (const uint16_t error = kernel.Load(name, true, module, to_start))
    {
        kernel.ReportNotLoaded(name);
        return error;
    }
    if (!kernel.Start(to_start))
    {
        kernel.ReportNotLoaded(name);
        kernel.Release(*module);
        return Kernel::DidNotStart;
    }
    return kernel.InstanceOf(*module);
}

uint16_t LoadLibrary(Kernel &kernel, uint32_t name)
{
    std::string text;
    if (!name || !kernel.guest.ReadString(name, text, MostNameLength))
        return Kernel::DidNotStart;
    return LoadLibraryNamed(kernel, text);
}

void FreeLibrary(Kernel &kernel, uint16_t handle)
{
    if (Module *module = kernel.ModuleOf(handle))
        kernel.Release(*module);
}

uint16_t FreeModule(Kernel &kernel, uint16_t handle)
{
    Module *module = kernel.ModuleOf(handle);
    if (!module)
        return 0;
    const uint16_t left = uint16_t(UsageOf(kernel, *module) - 1);
    kernel.Release(*module);
    return left;
}

// Starts a program: its instance, or an error; and its task in the high word.
uint32_t StartProgram(Kernel &kernel, const std::string &name, const CommandLine &tail, uint16_t show, uint16_t environment)
{
    Module *module = nullptr;
    std::vector<Module *> to_start;
    if (const uint16_t error = kernel.Load(name, false, module, to_start))
    {
        kernel.ReportNotLoaded(name);
        return error;
    }
    if (module->library)
    {
        if (kernel.Start(to_start))
            return kernel.InstanceOf(*module);
        kernel.ReportNotLoaded(name);
        kernel.Release(*module);
        return Kernel::DidNotStart;
    }
    const bool first = UsageOf(kernel, *module) == 1;
    const uint16_t instance = first ? kernel.InstanceOf(*module) : kernel.NewInstance(*module);
    if (!first && instance)
        kernel.NotifyLoaded(*module, Load16(kernel.Table(*module) + table::DataSegment));
    Task *task = instance ? kernel.AddTask(*module, instance, tail, show, environment) : nullptr;
    if (!task)
    {
        kernel.Release(*module);
        return Kernel::OutOfMemory;
    }
    task->to_start = std::move(to_start);
    const uint16_t handle = task->handle;
    kernel.YieldTask(); // it runs until it waits, yields or ends
    kernel.ShowErrorOf(handle);
    return uint32_t(handle) << 16 | instance;
}

uint16_t WinExec(Kernel &kernel, uint32_t command, uint16_t show)
{
    std::string text;
    if (!kernel.guest.ReadString(command, text))
        return FileNotFound;
    const size_t begin = text.find_first_not_of(" \t");
    text.erase(0, std::min(begin, text.size()));
    const size_t end = std::min(text.find_first_of(" \t"), text.size());
    std::string program = text.substr(0, end);
    if (program.empty())
    {
        kernel.Report(kernel.CallerPlace() + " called WinExec without the name of a program; it got the error \"file not found\"");
        return FileNotFound;
    }
    if (program.find('.', program.find_last_of("\\/:") + 1) == std::string::npos)
        program += ".EXE";
    CommandLine tail = {};
    text.erase(0, std::min(end + 1, text.size()));
    text.resize(std::min(text.size(), tail.size() - 2));
    tail[0] = uint8_t(text.size());
    std::copy(text.begin(), text.end(), tail.begin() + 1);
    return uint16_t(StartProgram(kernel, program, tail, show, 0));
}

// The block of parameters: environment, command line, how to show the window
// (a word 2 and the value), a pointer of 0. The new task is in DX, where
// MMSYSTEM takes it from.
uint32_t LoadModule(Kernel &kernel, uint32_t name, uint32_t parameters)
{
    std::string text;
    if (!name || !kernel.guest.ReadString(name, text, MostNameLength))
        return Kernel::DidNotStart;
    if (parameters == LibraryOnly)
        return LoadLibraryNamed(kernel, text);
    const uint8_t *block = kernel.guest.At(parameters, 14);
    if (!block)
        return Kernel::DidNotStart;
    CommandLine tail = {};
    const uint32_t command = Load32(block + 2);
    for (unsigned i = 0; i < tail.size(); ++i)
        if (const uint8_t *at = kernel.guest.At(command + i, 1))
            tail[i] = *at;
    const uint8_t *show = kernel.guest.At(Load32(block + 6), 4);
    const uint16_t show_command = show ? Load16(show + 2) : uint16_t(1);
    // An environment of its own is copied, as far as it has variables: each ends with a zero, and the last one with two.
    uint16_t environment = 0;
    if (const GlobalHeap::Block *given = Load16(block) ? kernel.heap.Find(Load16(block)) : nullptr)
    {
        const uint16_t from = given->selector;
        const uint8_t *const first = kernel.heap.Data(*given);
        constexpr uint8_t End[] = {0, 0};
        const auto length = uint32_t(std::search(first, first + given->size, std::begin(End), std::end(End)) - first);
        const uint32_t size = std::min(length + uint32_t(std::size(End)), given->size);
        if (GlobalHeap::Block *copy = kernel.heap.Allocate(size, 0, kernel.CurrentPsp(), true))
        {
            const GlobalHeap::Block *source = kernel.heap.Find(from);
            std::memcpy(kernel.heap.Data(*copy), kernel.heap.Data(*source), std::min(source->size, size));
            environment = copy->selector;
        }
    }
    return StartProgram(kernel, text, tail, show_command, environment);
}

// KERNEL's own module in DX, the first of the list
uint32_t GetModuleHandle(Kernel &kernel, uint32_t name)
{
    const Module *module = ByNameOrHandle(kernel, name);
    return uint32_t(name ? kernel.modules.front()->handle : 0) << 16 | (module ? module->handle : 0);
}

uint16_t GetModuleUsage(Kernel &kernel, uint16_t handle)
{
    const Module *module = kernel.ModuleBehind(handle);
    return module ? UsageOf(kernel, *module) : uint16_t(0);
}

uint16_t GetModuleFileName(Kernel &kernel, uint16_t handle, uint32_t buffer, uint16_t room)
{
    const Module *module = kernel.ModuleBehind(handle);
    return kernel.guest.WriteString(buffer, module ? module->path : "", room);
}

uint32_t GetProcAddress(Kernel &kernel, uint16_t handle, uint32_t name)
{
    // A program's functions are found only by the program itself, with 0.
    const Module *module = handle ? kernel.ModuleOf(handle) : kernel.current ? kernel.current->module : nullptr;
    if (!module || (handle && !module->library))
        return 0;
    if (!(name >> 16))
        return kernel.EntryPoint(*module, unsigned(name & 0x7fff));
    std::string text;
    return kernel.guest.ReadString(name, text, MostNameLength) ? kernel.EntryPoint(*module, text) : 0;
}

uint16_t GetExePtr(Kernel &kernel, uint16_t handle)
{
    const Module *module = kernel.ModuleBehind(handle);
    return module ? module->handle : uint16_t(0);
}

// Copies from another instance's data segment to the same place in the
// caller's.
uint16_t GetInstanceData(Kernel &kernel, uint16_t instance, uint16_t offset, uint16_t count)
{
    const uint16_t own = kernel.guest.cpu.registers.ds;
    const uint8_t *from = kernel.guest.At(FarPointer(uint16_t(instance | 1), offset), count);
    uint8_t *const to = kernel.guest.At(FarPointer(own, offset), count);
    if (!from || !to || from == to)
        return 0;
    std::memcpy(to, from, count);
    return count;
}

// A double word: USER looks at DX too.
uint32_t GetExpWinVer(Kernel &kernel, uint16_t handle)
{
    const Module *module = kernel.ModuleBehind(handle);
    return module ? Load16(kernel.Table(*module) + table::ExpectedVersion) : 0;
}

uint16_t GetExeVersion(Kernel &kernel)
{
    return kernel.current ? Load16(kernel.Database(*kernel.current) + tdb::ExpectedVersion) : uint16_t(0);
}

// MakeProcInstance's thunks belong to no module: MOV AX, data segment and
// JMP FAR function. This is the function; other addresses stay as they are.
uint32_t BehindThunk(const Kernel &kernel, uint32_t address)
{
    const uint8_t *const code = kernel.ModuleOf(uint16_t(address >> 16)) ? nullptr : kernel.guest.At(address, 8);
    return code && code[0] == 0xb8 && code[3] == 0xea ? Load32(code + 4) : address;
}

// A segment by an address in it, or by its number and its module
struct CodeSegment
{
    Module *module = nullptr;
    uint8_t *entry = nullptr;
    unsigned number = 0;
};
CodeSegment FindCode(const Kernel &kernel, uint32_t function)
{
    function = BehindThunk(kernel, function);
    const auto selector = uint16_t(function >> 16);
    CodeSegment found{kernel.ModuleOf(selector)};
    if (!found.module)
        return {};
    if (selector == found.module->handle)
    {
        found.number = function & 0xffff;
        found.entry = kernel.SegmentEntry(*found.module, found.number);
        return found;
    }
    while ((found.entry = kernel.SegmentEntry(*found.module, ++found.number)))
        if ((Load16(found.entry + table::Handle) | 7) == (selector | 7))
            return found;
    return {};
}

uint32_t PatchCodeHandle(Kernel &kernel, uint16_t handle)
{
    kernel.PatchCode(handle);
    return FarPointer(handle, handle);
}

// The selector in DX, the handle in AX; loads the segment.
uint32_t GetCodeHandle(Kernel &kernel, uint32_t function)
{
    const CodeSegment code = FindCode(kernel, function);
    if (!code.entry)
        return 0;
    const uint16_t handle = Load16(code.entry + table::Handle);
    if (const GlobalHeap::Block *block = kernel.heap.Find(handle); block && !block->size)
        kernel.LoadSegment(*code.module, code.number);
    return FarPointer(uint16_t(handle | 1), handle);
}

// The segment's entry of the module table, and how sectors are counted. The
// module is in ES, where USER takes it from.
uint16_t GetCodeInfo(Kernel &kernel, uint32_t function, uint32_t buffer)
{
    const CodeSegment code = FindCode(kernel, function);
    uint8_t *const at = kernel.guest.At(buffer, table::SegmentSize + 2);
    if (!code.entry || !at)
        return 0;
    const uint16_t shift = Load16(kernel.Table(*code.module) + table::Shift);
    std::memcpy(at, code.entry, table::SegmentSize);
    Store16(at + table::SegmentSize, shift);
    kernel.guest.cpu.registers.es = code.module->handle;
    return shift;
}

uint32_t HasGpHandler(Kernel &kernel, uint32_t address)
{
    return kernel.RecoveryOffset(uint16_t(address >> 16), uint16_t(address));
}

} // namespace

void AddModuleFunctions(Exports &table)
{
    table.Add(45, "LOADMODULE", LoadModule);
    table.Add(46, "FREEMODULE", FreeModule);
    table.Add(47, "GETMODULEHANDLE", GetModuleHandle);
    table.AddAlsoInCx(48, "GETMODULEUSAGE", GetModuleUsage);
    table.AddAlsoInCx(49, "GETMODULEFILENAME", GetModuleFileName);
    table.Add(50, "GETPROCADDRESS", GetProcAddress);
    table.Add(54, "GETINSTANCEDATA", GetInstanceData);
    table.Add(93, "GETCODEHANDLE", GetCodeHandle);
    table.Add(95, "LOADLIBRARY", LoadLibrary);
    table.Add(96, "FREELIBRARY", FreeLibrary);
    table.AddAlsoInCx(104, "GETCODEINFO", GetCodeInfo);
    table.Add(110, "PATCHCODEHANDLE", PatchCodeHandle);
    table.Add(105, "GETEXEVERSION", GetExeVersion);
    table.AddAlsoInCx(133, "GETEXEPTR", GetExePtr);
    table.Add(166, "WINEXEC", WinExec);
    table.Add(167, "GETEXPWINVER", GetExpWinVer);
    table.Add(338, "HASGPHANDLER", HasGpHandler);
}

} // namespace neo3x
