// SPDX-License-Identifier: GPL-2.0-or-later
// Programs that load themselves (SDK, Programmer's Reference, volume 1, chapter
// 24): KERNEL loads their first segment, and the functions there load the
// others. What the original does is in the program `selves`, and in
// docs/KERNEL.md where the SDK says something else.
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "cpu/native_cpu.h"
#include "kernel/exports.h"
#include "kernel/global_heap.h"
#include "kernel/kernel.h"
#include "kernel/module.h"

namespace neo3x
{

namespace
{

// The table at the beginning of the first segment: the program's functions,
// and places for the addresses of KERNEL's
namespace loader_table
{
constexpr unsigned Mark = 0, BootApp = 4, LoadAppSeg = 8, MyAlloc = 0x10, EntryAddrProc = 0x14, SetOwner = 0x24, Size = 0x28;
constexpr uint16_t MarkValue = 0x3041; // "A0"
} // namespace loader_table

constexpr unsigned SetOwnerNumber = 403; // of KERNEL's exports
constexpr uint16_t NoFile = 0xffff;

// Memory for a segment with these flags: the selector in AX, the handle in DX.
// Without a size there is only a handle, and AX is 0.
uint32_t MyAlloc(Kernel &kernel, uint16_t flags, uint16_t size, uint16_t shift)
{
    const uint32_t bytes = uint32_t(size) << (shift & 15);
    GlobalHeap::Block *const block = kernel.AllocateSegment(bytes, flags, kernel.CurrentPsp());
    if (!block)
        return 0;
    if (flags & table::IsData)
        block->kind = GlobalHeap::Block::DataSegment;
    return FarPointer(block->Handle(), bytes ? block->selector : uint16_t(0));
}

uint32_t EntryAddrProc(Kernel &kernel, uint16_t handle, uint16_t ordinal)
{
    const Module *const module = kernel.ModuleOf(handle);
    return module ? kernel.EntryPoint(*module, ordinal) : 0;
}

} // namespace

// Null, with the reason kept, if there is no such table.
uint8_t *Kernel::LoaderTable(const Module &module)
{
    const uint16_t first = Load16(SegmentEntry(module, 1) + table::Handle);
    uint8_t *const at = guest.At(FarPointer(first | 1, 0), loader_table::Size);
    if (at && Load16(at + loader_table::Mark) == loader_table::MarkValue)
        return at;
    load_failure = "it is marked as a program that loads itself, but has no loader in its first segment";
    return nullptr;
}

bool Kernel::FillLoaderTable(const Module &module)
{
    uint8_t *const at = LoaderTable(module);
    if (!at)
        return false;
    const Module &own = *modules.front();
    Store32(at + loader_table::MyAlloc, own_loader_functions.alloc);
    Store32(at + loader_table::EntryAddrProc, own_loader_functions.entry_address);
    Store32(at + loader_table::SetOwner, EntryPoint(own, SetOwnerNumber));
    return true;
}

uint32_t Kernel::CallOwnLoader(const Module &module, unsigned function, std::initializer_list<uint16_t> arguments)
{
    const uint8_t *const functions = LoaderTable(module);
    if (!functions)
        return 0;
    Registers entry = guest.cpu.registers;
    entry.ds = data_selector;
    return CallGuest(Load32(functions + function), entry, arguments);
}

// Opens the program's file for its loader while `use` runs.
bool Kernel::WithFileOf(const Module &module, const std::function<void(uint16_t file)> &use)
{
    Registers r = guest.cpu.registers;
    const uint32_t path = Scratch(module.path);
    r.ds = uint16_t(path >> 16);
    Registers::Low(r.edx, uint16_t(path));
    Registers::Low(r.eax, 0x3d00); // open, to read
    DosCall(r, false);
    if (r.eflags & Registers::Carry)
    {
        load_failure = "its file cannot be opened for its own loader";
        return false;
    }
    const uint16_t file = r.ax();
    use(file);
    Registers::Low(r.eax, 0x3e00); // close
    Registers::Low(r.ebx, file);
    DosCall(r, false);
    return true;
}

uint16_t Kernel::StartOwnLoader(Module &module)
{
    uint16_t result = 0;
    if (!LoadSegment(module, 1) || !WithFileOf(module, [&](uint16_t file) {
            result = uint16_t(CallOwnLoader(module, loader_table::BootApp, {module.handle, file}));
        }))
        return OutOfMemory;
    if (result < FirstHandle)
        return LoadFails(result ? result : uint16_t(OutOfMemory), "its own loader gave the error " + std::to_string(result));
    const uint8_t *const data = SegmentEntry(module, Load16(Table(module) + table::DataSegment));
    return !data || Load16(data + table::Handle) ? 0 : LoadFails(OutOfMemory, "its own loader did not give it a data segment");
}

bool Kernel::LoadWithOwnLoader(const Module &module, unsigned number)
{
    // The segment of the loader may have been thrown out itself. If not, it stays
    // as it is: some loaders unpack themselves there.
    const uint16_t first = Load16(SegmentEntry(module, 1) + table::Handle) | 1;
    if (!guest.At(FarPointer(first, 0), 1))
        SegmentMissing(first);
    uint8_t *const flags = SegmentEntry(module, number) + table::SegmentFlags;
    Store16(flags, uint16_t(Load16(flags) & ~table::Loaded));
    // First without a file. Many loaders refuse that, and get one then.
    bool loaded = false;
    const auto load = [&](uint16_t file) {
        loaded = uint16_t(CallOwnLoader(module, loader_table::LoadAppSeg, {module.handle, file, uint16_t(number)}));
    };
    load(NoFile);
    if (!loaded && !WithFileOf(module, load))
        return false;
    return loaded || SegmentFails(number, "the program's own loader refused it");
}

void AddOwnLoaderFunctions(Exports &table)
{
    // Some loaders look at CX for the result.
    table.AddAlsoInCx(0, "MyAlloc", MyAlloc);
    table.AddAlsoInCx(0, "EntryAddrProc", EntryAddrProc);
}

} // namespace neo3x
