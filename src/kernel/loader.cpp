// SPDX-License-Identifier: GPL-2.0-or-later
// Programs and libraries: the NE file format, its module table in memory,
// segments and their relocations, the start and the end of libraries.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "cpu/ldt.h"
#include "cpu/native_cpu.h"
#include "dos/disk.h"
#include "dos/files.h"
#include "kernel/global_heap.h"
#include "kernel/kernel.h"
#include "kernel/module.h"
#include "kernel/strings.h"
#include "kernel/task.h"

namespace neo3x
{

namespace
{

constexpr uint16_t SmallestStack = 0x1400;
constexpr unsigned ErrorsInFile = 0x2000;   // of the module's flags
constexpr unsigned LeastFreeResources = 10; // percent, to start a program
constexpr uint32_t WholeSegment = 0x10000;  // which a size of 0 stands for
constexpr unsigned UndefinedFunction = 120; // KERNEL's UndefDynlink
constexpr const char *NoMemory = "there is not enough memory";

// Reads a file's tables; what lies outside the file is 0.
class Reader
{
  public:
    explicit Reader(const std::vector<uint8_t> &bytes) : file(bytes) {}
    unsigned Byte(size_t at) const { return at < file.size() ? file[at] : 0; }
    unsigned Word(size_t at) const { return Byte(at) | Byte(at + 1) << 8; }
    uint32_t Long(size_t at) const { return Word(at) | uint32_t(Word(at + 2)) << 16; }
    std::string Name(size_t at) const
    {
        const size_t begin = std::min(at + 1, file.size()), length = std::min<size_t>(Byte(at), file.size() - begin);
        return std::string(file.begin() + long(begin), file.begin() + long(begin + length));
    }
    size_t Header() const { return Long(0x3c); }

  private:
    const std::vector<uint8_t> &file;
};

unsigned FileOffset(const Reader &file, unsigned sector) { return sector << file.Word(file.Header() + table::Shift); }

// The entry table of the file: bundles of one kind.
std::vector<Module::Entry> ReadEntries(const Reader &file)
{
    std::vector<Module::Entry> entries;
    size_t at = file.Header() + file.Word(file.Header() + table::Entries);
    while (const unsigned count = file.Byte(at))
    {
        const unsigned kind = file.Byte(at + 1);
        at += 2;
        for (unsigned i = 0; i < count; ++i)
        {
            Module::Entry entry;
            if (kind == 0xff) // flags, INT 3Fh, segment, offset
            {
                entry = {uint8_t(file.Byte(at + 3)), uint8_t(file.Byte(at)), uint16_t(file.Word(at + 4))};
                at += 6;
            }
            else if (kind) // flags, offset
            {
                entry = {uint8_t(kind), uint8_t(file.Byte(at)), uint16_t(file.Word(at + 1))};
                at += 3;
            }
            entries.push_back(entry);
        }
    }
    return entries;
}

void Append(std::vector<uint8_t> &to, unsigned word)
{
    to.push_back(uint8_t(word));
    to.push_back(uint8_t(word >> 8));
}

// And in memory: runs of entries with their first ordinal less one, the last,
// and where the next run is.
void AppendEntries(std::vector<uint8_t> &to, const std::vector<Module::Entry> &entries)
{
    size_t link = 0;
    for (size_t first = 0; first < entries.size();)
    {
        if (!entries[first].segment)
        {
            ++first;
            continue;
        }
        size_t end = first;
        while (end < entries.size() && entries[end].segment)
            ++end;
        if (link)
            Store16(&to[link], unsigned(to.size()));
        Append(to, unsigned(first));
        Append(to, unsigned(end));
        link = to.size();
        Append(to, 0);
        for (; first < end; ++first)
        {
            to.push_back(entries[first].segment);
            to.push_back(entries[first].flags);
            to.push_back(entries[first].segment);
            Append(to, entries[first].offset);
        }
    }
    if (!link)
        to.insert(to.end(), 6, 0);
}

// Contents in short form: records of how often, how many bytes, and the bytes
bool Unfold(const Reader &file, size_t at, uint32_t length, uint8_t *to, uint32_t room)
{
    constexpr unsigned RecordHeader = 4;
    for (const size_t end = at + length; at < end;)
    {
        const uint32_t times = file.Word(at), bytes = file.Word(at + 2), all = times * bytes;
        at += RecordHeader;
        if (at + bytes > end || all > room)
            return false;
        for (uint32_t i = 0; i < all; ++i)
            *to++ = uint8_t(file.Byte(at + i % bytes));
        room -= all;
        at += bytes;
    }
    return true;
}

uint16_t CheckFile(const Reader &file)
{
    const size_t header = file.Header();
    if (file.Word(0) != 0x5a4d || file.Word(0x18) < 0x40 || file.Word(header) != 0x454e)
        return Kernel::NotWindows;
    if (file.Byte(header + 2) < 4 || file.Word(header + table::Flags) & ErrorsInFile)
        return Kernel::WrongVersion;
    return 0;
}

// Why CheckFile refuses it
std::string WhyRefused(const Reader &file)
{
    if (file.Word(0) != 0x5a4d)
        return "it is not a Windows program";
    switch (file.Word(0x18) < 0x40 ? 0 : file.Word(file.Header()))
    {
    case 0x454e:
        return file.Word(file.Header() + table::Flags) & ErrorsInFile
                   ? "it is marked as faulty by the linker that made it"
                   : "it was made for a Windows older than neo3x supports";
    case 0x4550:
        return "it is a program for 32-bit Windows, not for Windows 3.1";
    case 0x454c:
    case 0x584c:
        return "it is a virtual device driver or a program for OS/2, not for Windows 3.1";
    default:
        return "it is a DOS program, and neo3x runs only Windows programs";
    }
}

} // namespace

uint16_t Kernel::LoadFails(uint16_t error, std::string why)
{
    load_failure = std::move(why);
    return error;
}

bool Kernel::SegmentFails(unsigned number, const std::string &why)
{
    load_failure = "its segment " + std::to_string(number) + " cannot be loaded: " + why;
    return false;
}

unsigned Kernel::SegmentNumber(const Module &module, uint16_t selector) const
{
    const GlobalHeap::Block *block = heap.Find(selector);
    for (unsigned number = 1; const uint8_t *entry = block ? SegmentEntry(module, number) : nullptr; ++number)
        if (Load16(entry + table::Handle) == block->Handle())
            return number;
    return 0;
}

uint8_t *Kernel::SegmentEntry(const Module &module, unsigned number) const
{
    uint8_t *const table = Table(module);
    return number && number <= Load16(table + table::SegmentCount)
               ? table + Load16(table + table::Segments) + (number - 1) * table::SegmentSize
               : nullptr;
}

Module *Kernel::FindModule(std::string_view name) const
{
    const auto found = std::find_if(modules.begin(), modules.end(),
                                    [&](const auto &module) { return SameText(module->name, name); });
    return found == modules.end() ? nullptr : found->get();
}

// By the name of the file it came from; what follows that name does not matter.
Module *Kernel::FindFile(std::string_view name) const
{
    name = name.substr(name.find_last_of("\\/:") + 1);
    const auto found = std::find_if(modules.begin(), modules.end(), [&](const auto &module) {
        return SameText(module->FileName(), name.substr(0, module->FileName().size()));
    });
    return found == modules.end() ? nullptr : found->get();
}

Module *Kernel::ModuleOf(uint16_t handle) const
{
    const GlobalHeap::Block *block = heap.Find(handle);
    if (!block)
        return nullptr;
    const auto found = std::find_if(modules.begin(), modules.end(),
                                    [&](const auto &module) { return module->handle == block->owner; });
    return found == modules.end() ? nullptr : found->get();
}

Module *Kernel::ModuleBehind(uint16_t handle) const
{
    if (Module *const module = ModuleOf(handle))
        return module;
    const GlobalHeap::Block *const block = heap.Find(handle);
    const Task *const task = block && block->size ? TaskOfPsp(block->owner) : nullptr;
    return task ? task->module : nullptr;
}

uint16_t Kernel::InstanceOf(const Module &module) const
{
    const uint8_t *entry = SegmentEntry(module, Load16(Table(module) + table::DataSegment));
    return entry ? Load16(entry + table::Handle) : module.handle;
}

uint32_t Kernel::EntryPoint(const Module &module, unsigned ordinal) const
{
    if (!ordinal || ordinal > module.entries.size())
        return 0;
    const Module::Entry &entry = module.entries[ordinal - 1];
    if (entry.segment == Module::ConstantSegment)
        return FarPointer(0xffff, entry.offset);
    const uint8_t *segment = SegmentEntry(module, entry.segment);
    return segment ? FarPointer(uint16_t(Load16(segment + table::Handle) | 1), entry.offset) : 0;
}

uint32_t Kernel::EntryPoint(const Module &module, std::string_view name) const
{
    return EntryPoint(module, OrdinalOf(module, name));
}

namespace
{

// Calls use(name, ordinal) for each exported name, until it returns true.
template <typename Use> void ForEachName(const Module &module, Use use)
{
    const Reader file(module.file);
    const size_t header = file.Header();
    for (size_t at : {header + file.Word(header + table::ResidentNames), size_t(file.Long(header + table::NonResidentNames))})
        // The first name is the module's own, or its description.
        for (bool first = true; at && file.Byte(at); at += file.Byte(at) + 3, first = false)
            if (!first && use(file.Name(at), file.Word(at + 1 + file.Byte(at))))
                return;
}

} // namespace

// The names are compared as they are in the file, the wanted one in upper case.
unsigned Kernel::OrdinalOf(const Module &module, std::string_view name) const
{
    if (!name.empty() && name[0] == '#')
    {
        unsigned ordinal = 0;
        for (const char c : name.substr(1))
        {
            if (c < '0' || c > '9')
                return 0;
            ordinal = (ordinal * 10 + unsigned(c - '0')) & 0xffff;
        }
        return ordinal & 0x7fff;
    }
    const std::string wanted = UpperText(name);
    unsigned found = 0;
    ForEachName(module, [&](const std::string &one, unsigned ordinal) {
        if (one == wanted)
            found = ordinal;
        return found != 0;
    });
    return found;
}

std::string Kernel::NameOf(const Module &module, unsigned ordinal) const
{
    std::string found;
    ForEachName(module, [&](const std::string &one, unsigned number) {
        if (number == ordinal)
            found = one;
        return number == ordinal;
    });
    return found;
}

std::string Kernel::FunctionAt(uint16_t code_selector, uint16_t offset) const
{
    const Module *const module = ModuleOf(code_selector);
    if (!module)
        return "a function of no module";
    const unsigned segment = SegmentNumber(*module, code_selector);
    unsigned found = 0;
    for (unsigned ordinal = 1; ordinal <= module->entries.size(); ++ordinal)
    {
        const Module::Entry &entry = module->entries[ordinal - 1];
        if (entry.segment == segment && entry.offset <= offset && (!found || entry.offset >= module->entries[found - 1].offset))
            found = ordinal;
    }
    const std::string name = NameOf(*module, found);
    return found ? module->name + "." + (name.empty() ? std::to_string(found) : name) : "a function of " + module->name;
}

Module *Kernel::AddModule(const std::string &path, std::vector<uint8_t> bytes, uint16_t &error)
{
    auto module = std::make_unique<Module>();
    module->path = path;
    module->file = std::move(bytes);
    const Reader file(module->file);
    if ((error = CheckFile(file)))
    {
        load_failure = WhyRefused(file);
        return nullptr;
    }
    const size_t header = file.Header();
    const auto offset = [&](unsigned field) { return file.Word(header + field); };
    const unsigned flags = offset(table::Flags), segments = offset(table::SegmentCount),
                   imports = offset(table::ImportCount);
    module->library = flags & table::IsLibrary;
    module->loads_itself = flags & table::LoadsItself;
    module->name = file.Name(header + offset(table::ResidentNames));
    module->entries = ReadEntries(file);

    std::vector<uint8_t> memory;
    const auto copy = [&](size_t from, size_t size) {
        const auto at = unsigned(memory.size());
        for (size_t i = 0; i < size; ++i)
            memory.push_back(uint8_t(file.Byte(from + i)));
        return at;
    };
    const auto place = [&](unsigned field, unsigned at) { Store16(&memory[field], at); };
    copy(header, table::HeaderSize);
    place(table::Segments, table::HeaderSize);
    for (unsigned i = 0; i < segments; ++i)
    {
        const unsigned at = copy(header + offset(table::Segments) + i * 8, 8) + table::SegmentFlags;
        Append(memory, 0); // its handle
        const unsigned kept = Load16(&memory[at]) & ~table::SegmentRing;
        if (module->loads_itself)
            place(at, kept & table::IsData ? kept : kept | table::OwnLoaderCode);
    }
    const unsigned names = offset(table::ResidentNames), resources = offset(table::Resources);
    place(table::Resources, copy(header + resources, resources < names ? names - resources : 0));
    size_t end = header + names;
    while (file.Byte(end))
        end += file.Byte(end) + 3;
    place(table::ResidentNames, copy(header + names, end + 1 - header - names));
    place(table::Imports, unsigned(memory.size()));
    memory.insert(memory.end(), imports * 2, 0);
    const unsigned imported = offset(table::ImportedNames), entries = offset(table::Entries);
    place(table::ImportedNames, copy(header + imported, imported < entries ? entries - imported : 1));
    place(table::Entries, unsigned(memory.size()));
    AppendEntries(memory, module->entries);
    place(table::LoadInfo, unsigned(memory.size()));
    memory.insert(memory.end(), {uint8_t(8 + path.size()), 1, 0, 0, 0, 0, 0, 0});
    memory.insert(memory.end(), path.begin(), path.end());
    memory.push_back(0);
    place(table::Usage, 0);
    place(table::Next, 0);
    const unsigned data = offset(table::DataSegment);
    place(table::DataSegmentEntry, data ? table::HeaderSize + (data - 1) * table::SegmentSize : 0);
    place(table::Flags, flags | (data ? table::HasData : 0u) | (module->library ? table::LoadedLibrary : 0u));
    if (!module->library)
        place(table::StackSize, std::max<unsigned>(offset(table::StackSize), SmallestStack));

    GlobalHeap::Block *block = memory.size() < WholeSegment ? heap.Allocate(uint32_t(memory.size()), 0, 0) : nullptr;
    if (!block)
    {
        error = LoadFails(OutOfMemory, memory.size() < WholeSegment ? NoMemory : "its tables are larger than 64 KB");
        return nullptr;
    }
    std::copy(memory.begin(), memory.end(), heap.Data(*block));
    module->handle = block->owner = block->selector;
    if (!modules.empty())
        Store16(Table(*modules.back()) + table::Next, module->handle);
    modules.push_back(std::move(module));
    AllocateSegments(*modules.back(), error);
    return modules.back().get();
}

GlobalHeap::Block *Kernel::AllocateSegment(uint32_t size, unsigned flags, uint16_t owner)
{
    unsigned memory = flags & table::SegmentMoveable ? GlobalHeap::Moveable : 0u;
    if (memory && flags & table::SegmentDiscardable)
        memory |= GlobalHeap::Discardable;
    return flags & table::IsData ? heap.Allocate(size, memory | GlobalHeap::ZeroInit, owner)
                                 : heap.AllocateCode(size, memory | GlobalHeap::ZeroInit, owner);
}

// Every segment gets its selector now, and its contents when it is needed. A
// loader of the program's own does the same for all but the first.
void Kernel::AllocateSegments(Module &module, uint16_t &error)
{
    const unsigned count = module.loads_itself ? 1 : Load16(Table(module) + table::SegmentCount),
                   data = Load16(Table(module) + table::DataSegment);
    for (unsigned number = 1; number <= count; ++number)
    {
        if (number == data)
            continue; // NewInstance
        const unsigned flags = Load16(SegmentEntry(module, number) + table::SegmentFlags);
        // Only libraries can have fixed segments.
        const GlobalHeap::Block *const block =
            AllocateSegment(0, module.library ? flags : flags | table::SegmentMoveable, module.handle);
        if (!block)
        {
            error = LoadFails(OutOfMemory, NoMemory);
            return;
        }
        uint8_t *const entry = SegmentEntry(module, number);
        Store16(entry + table::Handle, block->Handle());
        Store16(entry + table::SegmentFlags, flags | table::Allocated);
    }
}

uint32_t Kernel::TracedFunction(const Module &module, unsigned ordinal, uint32_t function)
{
    const auto selector = uint16_t(function >> 16);
    const Segment *const segment = guest.ldt.Find(selector);
    if (!segment || !segment->code)
        return function;
    // KERNEL's and the drivers' are stubs themselves.
    const uint8_t *const code = guest.At(function, 2);
    if (code && code[0] == 0xcd && code[1] == Guest::StubInterrupt)
        return function;
    uint32_t &stub = traced_functions[function];
    if (stub)
        return stub;
    if (!uint16_t(traced_code + Guest::StubSize) || !traced_code)
    {
        const GlobalHeap::Block *const block = heap.AllocateCode(WholeSegment, 0, modules.front()->handle);
        if (!block)
            return function;
        traced_code = FarPointer(block->selector, 0);
    }
    stub = traced_code;
    traced_code += Guest::StubSize;
    const std::string name = module.name + "." + NameOf(module, ordinal) + " (" + std::to_string(ordinal) + ")";
    const auto show = [this, name, function](Call &) {
        Registers &r = guest.cpu.registers;
        TraceForeignCall(name);
        // Go on in the function itself, as if it had been called at once.
        Registers::Low(r.esp, uint16_t(r.sp() - 4));
        r.cs = uint16_t(function >> 16);
        r.eip = function & 0xffff;
    };
    Guest::WriteStub(guest.memory.At(heap.Find(uint16_t(stub >> 16))->address + (stub & 0xffff)), guest.AddFunction({"traced", 0, show}));
    return stub;
}

// Copies a segment from the file and connects it with the others.
bool Kernel::Relocate(Module &module, unsigned number, uint8_t *data, uint32_t size)
{
    const Reader file(module.file);
    const uint8_t *entry = SegmentEntry(module, number);
    const unsigned flags = Load16(entry + table::SegmentFlags), sector = Load16(entry + table::Sector);
    const uint32_t length = Load16(entry + table::Length) ? Load16(entry + table::Length) : WholeSegment;
    if (!sector)
        return true;
    const size_t from = FileOffset(file, sector);
    if (from + length > module.file.size())
        return SegmentFails(number, "the file ends before it does");
    if (length > size)
        return SegmentFails(number, "it is larger than its place in memory");
    if (flags & table::Iterated)
    {
        if (!Unfold(file, from, length, data, size))
            return SegmentFails(number, "its contents, stored in short form, are damaged or larger than its place in memory");
    }
    else
        std::copy_n(module.file.begin() + long(from), length, data);
    if (!(flags & table::HasRelocations))
        return true;

    enum : unsigned { Internal, ByOrdinal, ByName, FloatingPoint, KindMask = 3, Additive = 4 };
    enum : unsigned { LowByte = 0, Selector = 2, Far = 3, Offset = 5 };
    const size_t records = from + length + 2;
    for (unsigned i = 0; i < file.Word(from + length); ++i)
    {
        const size_t record = records + i * 8;
        const unsigned address = file.Byte(record) & 15, target = file.Byte(record + 1), first = file.Word(record + 4),
                       second = file.Word(record + 6);
        unsigned at = file.Word(record + 2);
        if (at + 2 > size)
            return SegmentFails(number, "a relocation lies outside it");
        uint32_t value = 0;
        std::string wanted;
        if ((target & KindMask) == FloatingPoint)
        {
            // FWAIT and an instruction of the coprocessor: there is one, so the
            // FWAIT goes; one that stands alone becomes INT 3Dh.
            if (first == 6)
                Store16(data + at, 0x3dcd);
            else
                data[at] = uint8_t(data[at] - 0x0b);
            continue;
        }
        if ((target & KindMask) == Internal)
        {
            const uint8_t *segment = SegmentEntry(module, first & 0xff);
            value = (first & 0xff) == 0xff ? EntryPoint(module, second)
                    : segment              ? FarPointer(uint16_t(Load16(segment + table::Handle) | 1), second)
                                           : 0;
            wanted = "its own segment " + std::to_string(first & 0xff) + " or function " + std::to_string(second);
        }
        else if (first && first <= module.imports.size() && !module.imports[first - 1])
            wanted = "a function of a library that was removed before it";
        else if (first && first <= module.imports.size())
        {
            const Module &from_module = *module.imports[first - 1];
            const size_t name = file.Header() + file.Word(file.Header() + table::ImportedNames) + second;
            const bool by_ordinal = (target & KindMask) == ByOrdinal;
            value = by_ordinal ? EntryPoint(from_module, second) : EntryPoint(from_module, file.Name(name));
            if (trace && value && address == Far)
                value = TracedFunction(from_module, by_ordinal ? second : OrdinalOf(from_module, file.Name(name)), value);
            wanted = "the function " + (by_ordinal ? std::to_string(second) : file.Name(name)) + " of " + from_module.path;
        }
        if (!value)
        {
            Report(module.path + " needs " + (wanted.empty() ? "a library that it does not name" : wanted) +
                   ", which is not there; a program that calls it will be ended");
            value = EntryPoint(*modules.front(), UndefinedFunction);
        }
        const auto add = [&](unsigned place, unsigned word) {
            Store16(data + place, target & Additive ? Load16(data + place) + word : word);
        };
        for (unsigned left = size / 2; at + (address == Far ? 4 : address == LowByte ? 1 : 2) <= size && left; --left)
        {
            const unsigned next = address == LowByte ? 0xffffu : Load16(data + at);
            if (address == LowByte)
                data[at] = uint8_t(data[at] + value);
            else if (address == Selector)
                add(at, value >> 16);
            else if (address == Offset || address == Far)
                add(at, value & 0xffff);
            else
                return SegmentFails(number, "it has a relocation of an unknown kind");
            if (address == Far)
                add(at + 2, value >> 16);
            if (target & Additive || next == 0xffff)
                break;
            at = next;
        }
    }
    return true;
}

// Exported functions begin by loading their data segment from AX. Which one that
// is depends on the export: the module's own; in a program otherwise the one
// that MakeProcInstance put there, and in a library that of the caller.
void Kernel::PatchPrologues(const Module &module, unsigned number, uint8_t *data, uint32_t size)
{
    static constexpr uint8_t prologues[][3] = {{0x8c, 0xd8, 0x90}, {0x1e, 0x58, 0x90}}; // MOV AX,DS / PUSH DS, POP AX
    if (!Load16(Table(module) + table::DataSegment))
        return;
    for (const Module::Entry &entry : module.entries)
    {
        if (entry.segment != number || !entry.flags || entry.offset + 3u > size)
            continue;
        uint8_t *const code = data + entry.offset;
        if (std::memcmp(code, prologues[0], 3) != 0 && std::memcmp(code, prologues[1], 3) != 0)
            continue;
        if (entry.flags & Module::Entry::OwnData)
        {
            code[0] = 0xb8; // MOV AX, number
            Store16(code + 1, InstanceOf(module) | 1);
        }
        else if (module.library)
            std::memcpy(code, prologues[0], 3);
        else
            std::memset(code, 0x90, 3); // NOP
    }
}

void Kernel::PatchCode(uint16_t handle)
{
    const GlobalHeap::Block *const block = heap.Find(handle);
    const Module *const module = block && block->code && block->size ? ModuleOf(block->selector) : nullptr;
    if (module)
        PatchPrologues(*module, SegmentNumber(*module, block->selector), heap.Data(*block), block->size);
}

bool Kernel::LoadSegment(Module &module, unsigned number)
{
    if (module.loads_itself && number > 1)
        return LoadWithOwnLoader(module, number);
    const uint8_t *entry = SegmentEntry(module, number);
    GlobalHeap::Block *block = heap.Find(Load16(entry + table::Handle));
    const auto size = [](unsigned word) { return word ? word : WholeSegment; };
    // KRNL386 gives two bytes more, for those who read a word at the end.
    constexpr uint32_t Spare = 2;
    const uint32_t bytes = std::min(WholeSegment, Spare + std::max(size(Load16(entry + table::Room)),
                                                                   Load16(entry + table::Sector) ? size(Load16(entry + table::Length)) : 0));
    if (!block || !heap.Resize(*block, bytes, true))
        return SegmentFails(number, NoMemory);
    uint8_t *const data = heap.Data(*block);
    if (!Relocate(module, number, data, block->size))
        return false;
    if (block->code)
        PatchPrologues(module, number, data, block->size);
    entry = SegmentEntry(module, number); // it may have moved
    Store16(SegmentEntry(module, number) + table::SegmentFlags, Load16(entry + table::SegmentFlags) | table::Loaded);
    return !module.loads_itself || FillLoaderTable(module);
}

// The automatic data segment: static data, stack, local heap. Each instance of
// a program has its own; a library has one.
uint16_t Kernel::NewInstance(Module &module)
{
    const uint8_t *header = Table(module);
    const unsigned number = Load16(header + table::DataSegment);
    const uint8_t *entry = SegmentEntry(module, number);
    if (!entry)
        return module.handle;
    const unsigned flags = Load16(entry + table::SegmentFlags);
    const uint32_t data = Load16(entry + table::Room) ? Load16(entry + table::Room) : WholeSegment;
    const uint32_t size = data + Load16(header + table::HeapSize) + (module.library ? 0u : Load16(header + table::StackSize));
    const bool moveable = flags & table::SegmentMoveable || !module.library;
    GlobalHeap::Block *block = heap.Allocate(std::min(size, WholeSegment),
                                             GlobalHeap::ZeroInit | (moveable ? unsigned(GlobalHeap::Moveable) : 0u),
                                             module.handle);
    if (!block)
        return LoadFails(0, NoMemory);
    block->kind = GlobalHeap::Block::DataSegment;
    uint8_t *const own = SegmentEntry(module, number);
    Store16(own + table::Handle, block->Handle());
    Store16(own + table::SegmentFlags, flags | table::Allocated | table::Loaded);
    const uint16_t handle = block->Handle();
    const bool loaded = module.loads_itself ? LoadWithOwnLoader(module, number)
                                            : Relocate(module, number, heap.Data(*block), block->size);
    return loaded ? handle : uint16_t(0);
}

std::string Kernel::SearchFile(std::string_view name, DosError &error) const
{
    const auto exists = [&](const std::string &path) {
        if (IsReplaced(path))
            return NoError;
        unsigned attributes = 0;
        const DosError result = dos.AfterFailure(0, dos.WithDisk([&] { return dos.files.Attributes(path, attributes); }));
        return result == NoError && attributes & Directory ? FileNotFound : result;
    };
    std::string full = dos.FullPathOf(name, error);
    if (error)
        return "";
    error = exists(full);
    if (!error || name.find_first_of("\\/:") != std::string_view::npos)
        return error ? "" : full;
    const std::string file = full.substr(full.rfind('\\'));
    for (const std::string &directory : SearchFolders())
    {
        full = directory + file;
        if (!exists(full))
        {
            error = NoError;
            return full;
        }
    }
    error = FileNotFound;
    return "";
}

// Windows' folders and that of the program. (PATH has only C:\WINDOWS.)
std::vector<std::string> Kernel::SearchFolders() const
{
    std::vector<std::string> folders = {WindowsDirectory, SystemDirectory};
    if (current)
    {
        const std::string &path = current->module->path;
        const std::string own = path.substr(0, path.rfind('\\'));
        if (std::find(folders.begin(), folders.end(), own) == folders.end())
            folders.push_back(own);
    }
    std::copy_if(path_folders.begin(), path_folders.end(), std::back_inserter(folders),
                 [&](const std::string &one) { return std::find(folders.begin(), folders.end(), one) == folders.end(); });
    return folders;
}

std::vector<uint8_t> Kernel::ModuleFile(const std::string &path) const
{
    for (const std::string &one : {path, path.substr(path.rfind('\\') + 1)})
        if (const auto replaced = replaced_files.find(one); replaced != replaced_files.end())
            return replaced->second;
    return dos.files.Contents(path);
}

// A module and what it imports, not yet connected. It goes on after a library
// that is not there: there is a box for each. One that cannot be used goes at once.
uint16_t Kernel::AddWithImports(const std::string &path, Module *&module, std::vector<Module *> &added, MissingLibraries &missing)
{
    uint16_t error = 0;
    module = AddModule(path, ModuleFile(path), error);
    if (module)
        added.push_back(module);
    if (error)
        return error;
    const Reader file(module->file);
    const size_t header = file.Header();
    // Programs for Windows 2 have libraries that are called so, and get no others (docs/KERNEL.md).
    constexpr uint16_t Windows3 = 0x0300;
    const std::string extension = file.Word(header + table::ExpectedVersion) < Windows3 ? ".EXE" : ".DLL";
    std::string why; // the first reason
    const auto fails = [&](const std::string &reason) {
        if (why.empty())
            why = reason;
    };
    for (unsigned i = 0; i < file.Word(header + table::ImportCount); ++i)
    {
        const unsigned offset = file.Word(header + file.Word(header + table::Imports) + i * 2);
        const std::string name = file.Name(header + file.Word(header + table::ImportedNames) + offset);
        Module *imported = FindModule(name);
        if (!imported)
        {
            DosError not_found;
            const std::string library = SearchFile(name + extension, not_found);
            if (not_found)
            {
                fails(WhyLibraryMissing(name + extension));
                missing.emplace_back(name + extension, path);
                ShowMissingFile(name + extension);
                continue;
            }
            const size_t before = added.size();
            if (AddWithImports(library, imported, added, missing))
            {
                fails("it needs " + library + ", which cannot be loaded: " + load_failure);
                RemoveAfter(added, before);
                continue;
            }
        }
        module->imports.push_back(imported);
        Store16(Table(*module) + Load16(Table(*module) + table::Imports) + i * 2, imported->handle);
    }
    return why.empty() ? uint16_t(0) : LoadFails(FileNotFound, why);
}

// Takes away the last ones that were added, down to `count`.
void Kernel::RemoveAfter(std::vector<Module *> &added, size_t count)
{
    for (; added.size() > count; added.pop_back())
        Remove(*added.back());
}

// The module and everything it needs, each once; importers first.
std::vector<Module *> Kernel::Closure(Module &module) const
{
    std::vector<Module *> all = {&module};
    for (size_t i = 0; i < all.size(); ++i)
        for (Module *imported : all[i]->imports)
            if (imported && std::find(all.begin(), all.end(), imported) == all.end())
                all.push_back(imported);
    return all;
}

uint16_t Kernel::Load(const std::string &name, bool only_library, Module *&module, std::vector<Module *> &to_start)
{
    static constexpr const char *a_program = "it is a program, not a library";
    load_failure.clear();
    if (name.empty())
        return LoadFails(FileNotFound, "it has no name");
    module = FindFile(name);
    if (!module)
    {
        const std::string_view last = std::string_view(name).substr(name.find_last_of("\\/:") + 1);
        module = FindModule(last.substr(0, last.find('.')));
    }
    const auto enough_resources = [this] {
        if (FreeResources() >= LeastFreeResources)
            return true;
        LoadFails(OutOfMemory, "less than " + std::to_string(LeastFreeResources) +
                                   "% of the memory for windows and drawing (USER's and GDI's heaps) is free");
        return false;
    };
    std::vector<Module *> added;
    MissingLibraries missing;
    uint16_t error = 0;
    if (!module)
    {
        DosError not_found;
        const std::string path = SearchFile(name, not_found);
        if (not_found)
        {
            if (only_library)
                ShowMissingFile(UpperText(name.substr(name.find_last_of("\\/:") + 1)));
            return LoadFails(not_found, WhyNotFound(name, not_found));
        }
        const std::vector<uint8_t> bytes = ModuleFile(path);
        const Reader file(bytes);
        if ((error = CheckFile(file)))
            return LoadFails(error, WhyRefused(file));
        const bool library = file.Word(file.Header() + table::Flags) & table::IsLibrary;
        if (only_library && !library)
            return LoadFails(IsProgram, a_program);
        if (!library && !enough_resources())
            return OutOfMemory;
        error = AddWithImports(path, module, added, missing);
    }
    else if (only_library && !module->library)
        return LoadFails(IsProgram, a_program);
    else if (!module->library && !enough_resources())
        return OutOfMemory;
    for (Module *one : added)
    {
        if (error)
            break;
        if (one->loads_itself)
        {
            error = StartOwnLoader(*one);
            if (!error)
                LoadPreloadedResources(*one);
            continue;
        }
        // First its data segment, whose selector the others may contain
        if (!NewInstance(*one))
            error = OutOfMemory;
        const unsigned data = Load16(Table(*one) + table::DataSegment);
        for (unsigned number = 1; !error && SegmentEntry(*one, number); ++number)
            if (number != data && Load16(SegmentEntry(*one, number) + table::SegmentFlags) & table::Preload &&
                !LoadSegment(*one, number))
                error = OutOfMemory;
        if (!error)
            LoadPreloadedResources(*one);
    }
    for (const Module *one : added)
        for (unsigned number = 1; !error && SegmentEntry(*one, number); ++number)
            if (Load16(SegmentEntry(*one, number) + table::SegmentFlags) & table::Loaded)
                NotifyLoaded(*one, number);
    if (error)
    {
        const std::string why = load_failure; // USER, which is told, may load segments
        RemoveAfter(added, 0);
        return LoadFails(error, why + ListMissing(missing));
    }
    for (Module *one : Closure(*module))
        Store16(Table(*one) + table::Usage, Load16(Table(*one) + table::Usage) + 1);
    // What a library imports starts before it.
    const std::function<void(Module *)> add = [&](Module *one) {
        const auto position = std::find(added.begin(), added.end(), one);
        if (position == added.end())
            return;
        added.erase(position);
        for (Module *imported : one->imports)
            add(imported);
        if (one->library)
            to_start.push_back(one);
    };
    add(module);
    return 0;
}

bool Kernel::Start(const std::vector<Module *> &to_start)
{
    for (Module *module : to_start)
    {
        TellUser(*module, LibraryLoaded);
        const uint8_t *header = Table(*module);
        const uint8_t *segment = SegmentEntry(*module, Load16(header + table::StartSegment));
        module->started = true;
        if (!segment)
            continue;
        Registers entry = guest.cpu.registers;
        const uint16_t instance = InstanceOf(*module);
        entry.ds = instance | 1;
        entry.es = 0;
        Registers::Low(entry.eax, 1);
        Registers::Low(entry.ecx, Load16(header + table::HeapSize));
        Registers::Low(entry.edx, entry.ds);
        Registers::Low(entry.edi, instance);
        Registers::Low(entry.esi, 0);
        const uint32_t start = FarPointer(uint16_t(Load16(segment + table::Handle) | 1), Load16(header + table::StartIp));
        NotifyLibraryStarts(*module, start);
        load_failure = module->path + " was ended while it started"; // if the call does not return
        if (!uint16_t(CallGuest(start, entry, {})))
        {
            load_failure = module->path + " refused to start";
            ReportWithCalls(load_failure);
            return false;
        }
    }
    return true;
}

void Kernel::CallExitFunction(Module &module, uint16_t reason)
{
    const uint32_t function = EntryPoint(module, "WEP");
    if (!module.library || !module.started || !function)
        return;
    module.started = false;
    const Registers before = guest.cpu.registers;
    Registers entry = before;
    entry.ds = InstanceOf(module) | 1;
    entry.es = 0;
    const ExitFunction outer = std::exchange(exit_function, {&module, current});
    try
    {
        CallGuest(function, entry, {reason});
    }
    catch (const ExitFunctionFailed &)
    {
        guest.cpu.registers = before;
    }
    catch (...) // the task ends, or Windows
    {
        exit_function = outer;
        throw;
    }
    exit_function = outer;
}

void Kernel::Release(Module &module)
{
    constexpr uint16_t Leaves = 0x8000; // what the original shows meanwhile
    if (module.goes)
        return;
    const std::vector<Module *> all = Closure(module);
    const auto usage = [this](const Module &one) { return Table(one) + table::Usage; };
    for (const Module *const one : all)
        if (Load16(usage(*one)))
            Store16(usage(*one), Load16(usage(*one)) - 1u);
    // What it used goes before it, the newest first. The exit functions of all those are
    // called before the first is removed, so that each still finds the others (program
    // `layers`). It is the last, also for a program, which is the running task until then.
    std::vector<Module *> others;
    for (auto one = modules.rbegin(); one != modules.rend(); ++one)
        if (one->get() != &module && !(*one)->goes && std::find(all.begin(), all.end(), one->get()) != all.end() && !Load16(usage(**one)))
            others.push_back(one->get());
    for (Module *const one : others)
        one->goes = true;
    module.goes = !Load16(usage(module));
    if (module.goes)
        Store16(usage(module), Leaves);
    for (Module *const one : others)
        CallExitFunction(*one, 0);
    for (Module *const one : others)
        Remove(*one);
    if (!module.goes)
        return;
    Store16(usage(module), 0);
    CallExitFunction(module, 0);
    Remove(module);
}

void Kernel::Remove(Module &module)
{
    if (module.library)
    {
        // USER removes the window classes of a module only if it is 1 in use.
        Store16(Table(module) + table::Usage, 1);
        TellUser(module, LibraryUnloaded);
    }
    NotifyModuleGoes(module);
    const auto found = std::find_if(modules.begin(), modules.end(), [&](const auto &one) { return one.get() == &module; });
    Store16(Table(**(found - 1)) + table::Next, Load16(Table(module) + table::Next));
    heap.FreeOwned(module.handle); // its table too
    for (const auto &other : modules)
        std::replace(other->imports.begin(), other->imports.end(), &module, static_cast<Module *>(nullptr));
    modules.erase(found);
}

} // namespace neo3x
