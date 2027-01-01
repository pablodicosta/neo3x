// SPDX-License-Identifier: GPL-2.0-or-later
// Resources. The module table has the file's resource table: a word, how
// lengths and offsets are shifted, then the types, each with its resources. A
// type's function, its handler, reads a resource into memory; USER replaces
// the one for icons and cursors.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "cpu/bytes.h"
#include "kernel/exports.h"
#include "kernel/global_heap.h"
#include "kernel/kernel.h"
#include "kernel/module.h"
#include "kernel/strings.h"

namespace neo3x
{

namespace
{

constexpr unsigned FirstType = 2;
// A type: its name, how many resources follow, their handler
constexpr unsigned TypeName = 0, TypeCount = 2, TypeHandler = 4, TypeSize = 8;
// A resource
constexpr unsigned FilePlace = 0, FileLength = 2, ResourceFlags = 4, ResourceName = 6, ResourceHandle = 8, Used = 10,
                   ResourceSize = 12;
constexpr unsigned InMemory = 4, PreloadResource = 0x40, DiscardableResource = 0x1000;
constexpr unsigned NumberMark = 0x8000; // a name that is a number

// The resource table of a module. An address in it is good until something is
// allocated.
class ResourceTable
{
  public:
    ResourceTable(const Kernel &kernel, const Module &module)
        : table(kernel.Table(module)), start(Load16(table + table::Resources))
    {
        if (start == Load16(table + table::ResidentNames))
            start = 0; // the file has none
    }

    unsigned Shift() const { return Load16(table + start) & 15; }
    uint8_t *At(unsigned offset) const { return table + offset; }

    // Calls use(type, resource), offsets in the module table, for each resource
    // until one answers true.
    template <typename Use> bool Any(Use use) const
    {
        for (unsigned type = start + FirstType; start && Load16(At(type)); type = Next(type))
            for (unsigned i = 0; i < Load16(At(type + TypeCount)); ++i)
                if (use(type, type + TypeSize + i * ResourceSize))
                    return true;
        return false;
    }

    struct Name
    {
        unsigned number = 0;
        std::string text; // in upper case; empty for a number
    };
    unsigned FindType(const Name &wanted) const
    {
        for (unsigned type = start + FirstType; start && Load16(At(type)); type = Next(type))
            if (Is(Load16(At(type + TypeName)), wanted))
                return type;
        return 0;
    }
    unsigned Find(unsigned type, const Name &wanted) const
    {
        for (unsigned i = 0; type && i < Load16(At(type + TypeCount)); ++i)
            if (const unsigned resource = type + TypeSize + i * ResourceSize;
                Is(Load16(At(resource + ResourceName)), wanted))
                return resource;
        return 0;
    }

  private:
    unsigned Next(unsigned type) const { return type + TypeSize + Load16(At(type + TypeCount)) * ResourceSize; }
    bool Is(unsigned name, const Name &wanted) const
    {
        if (name & NumberMark)
            return wanted.number && name == (wanted.number | NumberMark);
        const uint8_t *text = At(start + name);
        return !wanted.text.empty() && wanted.text == std::string(text + 1, text + 1 + *text);
    }

    uint8_t *table;
    unsigned start;
};

// A number in place of the pointer, "#123", or a name
ResourceTable::Name ReadName(const Kernel &kernel, uint32_t pointer)
{
    ResourceTable::Name name;
    if (!(pointer >> 16))
        name.number = pointer & 0x7fff;
    else if (kernel.guest.ReadString(pointer, name.text) && name.text.size() > 1 && name.text[0] == '#')
    {
        for (size_t i = 1; i < name.text.size() && name.text[i] >= '0' && name.text[i] <= '9'; ++i)
            name.number = (name.number * 10 + unsigned(name.text[i] - '0')) & 0xffff;
        name.text.clear();
    }
    name.text = UpperText(name.text);
    return name;
}

// A resource by what LoadResource and its relatives get
struct Resource
{
    Module *module = nullptr;
    unsigned type = 0, offset = 0; // 0: there is no such resource
};
Resource Find(const Kernel &kernel, uint16_t handle, uint16_t offset)
{
    Resource found{kernel.ModuleOf(handle)};
    if (found.module)
        ResourceTable(kernel, *found.module).Any([&](unsigned type, unsigned resource) {
            if (resource != offset)
                return false;
            found.type = type;
            found.offset = offset;
            return true;
        });
    return found;
}
// By its memory
Resource FindMemory(const Kernel &kernel, uint16_t handle)
{
    Resource found{kernel.ModuleOf(handle)};
    if (found.module)
    {
        const ResourceTable table(kernel, *found.module);
        table.Any([&](unsigned type, unsigned resource) {
            if (!handle || Load16(table.At(resource + ResourceHandle)) != handle)
                return false;
            found.type = type;
            found.offset = resource;
            return true;
        });
    }
    return found;
}

uint8_t *Field(const Kernel &kernel, const Resource &resource, unsigned field)
{
    return kernel.Table(*resource.module) + resource.offset + field;
}

uint32_t SizeOf(const Kernel &kernel, const Resource &resource)
{
    return uint32_t(Load16(Field(kernel, resource, FileLength))) << ResourceTable(kernel, *resource.module).Shift();
}

// Without a size it is empty, until it is read.
GlobalHeap::Block *Allocate(Kernel &kernel, const Resource &resource, uint32_t size)
{
    const bool discardable = Load16(Field(kernel, resource, ResourceFlags)) & DiscardableResource;
    const unsigned flags = GlobalHeap::Moveable | (discardable ? unsigned(GlobalHeap::Discardable) : 0u);
    return size ? kernel.heap.Allocate(size, flags, resource.module->handle)
                : kernel.heap.AllocateEmpty(SizeOf(kernel, resource), flags, resource.module->handle);
}

// Reads a resource as it is in the file, into the memory given or into new.
uint16_t Read(Kernel &kernel, uint16_t memory, const Resource &resource)
{
    if (!resource.offset)
        return 0;
    if (!memory)
        memory = Load16(Field(kernel, resource, ResourceHandle));
    const uint32_t size = SizeOf(kernel, resource);
    const size_t from = size_t(Load16(Field(kernel, resource, FilePlace)))
                        << ResourceTable(kernel, *resource.module).Shift();
    GlobalHeap::Block *block = memory ? kernel.heap.Find(memory) : Allocate(kernel, resource, size);
    const std::vector<uint8_t> &file = resource.module->file;
    if (!block || from + size > file.size() || (block->size < size && !kernel.heap.Resize(*block, size, false)))
        return 0;
    std::copy_n(file.begin() + long(from), size, kernel.heap.Data(*block));
    return block->Handle();
}

uint16_t DefaultHandler(Kernel &kernel, uint16_t memory, uint16_t module, uint16_t resource)
{
    return Read(kernel, memory, Find(kernel, module, resource));
}

uint16_t CallHandler(Kernel &kernel, uint16_t memory, uint16_t module, const Resource &resource)
{
    const uint32_t handler = Load32(kernel.Table(*resource.module) + resource.type + TypeHandler);
    return uint16_t(kernel.CallGuest(handler, kernel.guest.cpu.registers, {memory, module, uint16_t(resource.offset)}));
}

// The resource compiler of Windows 3.0 gave numbers to resources with names, and put
// the names into a table, itself a resource. Its entries: their length, the numbers
// of the type and the resource, and their names, which may be empty. The first that
// fits counts, before the names in the file's own table (program `named`).
void UseNameTable(const ResourceTable &table, const std::vector<uint8_t> &file, ResourceTable::Name &name, ResourceTable::Name &type)
{
    constexpr unsigned NameTable = 15, NumbersSize = 6;
    const unsigned names = table.FindType({NameTable, ""});
    if (!names || name.text.empty())
        return;
    const size_t begin = size_t(Load16(table.At(names + TypeSize + FilePlace))) << table.Shift();
    const size_t end = std::min(file.size(), begin + (size_t(Load16(table.At(names + TypeSize + FileLength))) << table.Shift()));
    for (size_t at = begin; at + NumbersSize < end && Load16(&file[at]);)
    {
        const size_t next = std::min(end, at + Load16(&file[at]));
        const std::string texts(file.begin() + ptrdiff_t(std::min(at + NumbersSize, next)), file.begin() + ptrdiff_t(next));
        const size_t between = std::min(texts.find('\0'), texts.size());
        const std::string own_type = UpperText(texts.substr(0, between)), own_name = UpperText(texts.c_str() + std::min(between + 1, texts.size()));
        const unsigned type_number = Load16(&file[at + 2]), number = Load16(&file[at + 4]);
        if (own_name == name.text && (type.text.empty() ? type_number == type.number : own_type == type.text))
        {
            // A number without the mark finds nothing, as on the original.
            name = {number & NumberMark ? number & ~NumberMark : 0, ""};
            if (!type.text.empty())
                type = {type_number & NumberMark ? type_number & ~NumberMark : 0, ""};
            return;
        }
        at = next;
    }
}

uint16_t FindResource(Kernel &kernel, uint16_t handle, uint32_t name, uint32_t type)
{
    const Module *module = kernel.ModuleOf(handle);
    if (!module)
        return 0;
    const ResourceTable table(kernel, *module);
    ResourceTable::Name wanted_name = ReadName(kernel, name), wanted_type = ReadName(kernel, type);
    UseNameTable(table, module->file, wanted_name, wanted_type);
    return uint16_t(table.Find(table.FindType(wanted_type), wanted_name));
}

void SetInMemory(const Kernel &kernel, const Resource &resource, bool in_memory)
{
    uint8_t *const flags = Field(kernel, resource, ResourceFlags);
    Store16(flags, (Load16(flags) & ~InMemory) | (in_memory ? InMemory : 0u));
}

// Neither thrown out nor gone
bool IsLoaded(Kernel &kernel, uint16_t memory)
{
    const GlobalHeap::Block *block = kernel.heap.Find(memory);
    return block && block->size;
}

uint16_t LoadResource(Kernel &kernel, uint16_t handle, uint16_t offset)
{
    const Resource resource = Find(kernel, handle, offset);
    if (!resource.offset)
        return 0;
    uint16_t memory = Load16(Field(kernel, resource, ResourceHandle));
    if (!memory)
    {
        // One that can be thrown out is not read before it is locked.
        if (Load16(Field(kernel, resource, ResourceFlags)) & DiscardableResource)
        {
            const GlobalHeap::Block *block = Allocate(kernel, resource, 0);
            memory = block ? block->Handle() : uint16_t(0);
        }
        else
            memory = CallHandler(kernel, 0, handle, resource);
        if (!memory)
            return 0;
        Store16(Field(kernel, resource, ResourceHandle), memory);
    }
    // One that came with the module waits for its first use: USER's handlers
    // make pointers and icons fit the screen then.
    else if (IsLoaded(kernel, memory) && !(Load16(Field(kernel, resource, ResourceFlags)) & InMemory) &&
             !CallHandler(kernel, memory, handle, resource))
        return 0;
    if (IsLoaded(kernel, memory))
        SetInMemory(kernel, resource, true);
    uint8_t *const used = Field(kernel, resource, Used);
    Store16(used, Load16(used) + 1u);
    return memory;
}

uint32_t LockResource(Kernel &kernel, uint16_t memory)
{
    GlobalHeap::Block *block = kernel.heap.Find(memory);
    if (!block)
        return 0;
    if (!block->size)
    {
        const Resource resource = FindMemory(kernel, memory);
        if (!resource.offset || !CallHandler(kernel, memory, resource.module->handle, resource))
            return 0;
        SetInMemory(kernel, resource, true);
    }
    return kernel.LockMemory(memory);
}

uint16_t FreeResource(Kernel &kernel, uint16_t memory)
{
    const Resource resource = FindMemory(kernel, memory);
    if (resource.offset)
    {
        uint8_t *const used = Field(kernel, resource, Used);
        const unsigned uses = Load16(used);
        if (uses)
            Store16(used, uses - 1);
        if (uses > 1)
            return memory;
        if (uses && Load16(Field(kernel, resource, ResourceFlags)) & DiscardableResource)
            return 0; // stays until there is no room
        Store16(Field(kernel, resource, ResourceHandle), 0);
        SetInMemory(kernel, resource, false);
    }
    GlobalHeap::Block *const block = kernel.heap.Find(memory);
    return !block || kernel.FreeForProgram(*block) ? uint16_t(0) : memory;
}

// The module's file, opened, at the resource
uint16_t AccessResource(Kernel &kernel, uint16_t handle, uint16_t offset)
{
    const Resource resource = Find(kernel, handle, offset);
    uint16_t file = 0;
    if (!resource.offset || kernel.dos.OpenPath(resource.module->path, 0, file))
        return 0xffff;
    uint32_t position = 0;
    kernel.dos.Seek(file,
                    int32_t(Load16(Field(kernel, resource, FilePlace)) << ResourceTable(kernel, *resource.module).Shift()),
                    0, position);
    return file;
}

uint32_t SizeofResource(Kernel &kernel, uint16_t handle, uint16_t offset)
{
    const Resource resource = Find(kernel, handle, offset);
    return resource.offset ? SizeOf(kernel, resource) : 0;
}

uint16_t AllocResource(Kernel &kernel, uint16_t handle, uint16_t offset, uint32_t size)
{
    const Resource resource = Find(kernel, handle, offset);
    if (!resource.offset)
        return 0;
    const GlobalHeap::Block *block = Allocate(kernel, resource, size ? size : SizeOf(kernel, resource));
    return block ? block->Handle() : uint16_t(0);
}

uint32_t SetResourceHandler(Kernel &kernel, uint16_t handle, uint32_t type_name, uint32_t function)
{
    const Module *module = kernel.ModuleOf(handle);
    if (!module)
        return 0;
    const ResourceTable table(kernel, *module);
    const unsigned type = table.FindType(ReadName(kernel, type_name));
    if (!type)
        return 0;
    const uint32_t old = Load32(table.At(type + TypeHandler));
    Store32(table.At(type + TypeHandler), function);
    return old;
}

// Memory that belongs to a module, like a resource; USER makes cursors so.
uint16_t DirectResAlloc(Kernel &kernel, uint16_t handle, uint16_t, uint16_t size)
{
    const Module *module = kernel.ModuleOf(handle);
    const GlobalHeap::Block *block = module ? kernel.heap.Allocate(size, GlobalHeap::Moveable, module->handle) : nullptr;
    return block ? block->Handle() : uint16_t(0);
}

} // namespace

uint16_t Kernel::ResourceType(uint16_t handle) const
{
    constexpr unsigned IsNumber = 0x8000;
    const Resource resource = FindMemory(*this, handle);
    const unsigned name = resource.offset ? Load16(Table(*resource.module) + resource.type + TypeName) : 0u;
    return uint16_t(name & IsNumber ? name & ~IsNumber : 0u);
}

void Kernel::LoadPreloadedResources(Module &module)
{
    std::vector<Resource> wanted;
    const ResourceTable table(*this, module);
    table.Any([&](unsigned type, unsigned resource) {
        Store32(table.At(type + TypeHandler), default_resource_handler);
        if (Load16(table.At(resource + ResourceFlags)) & PreloadResource)
            wanted.push_back({&module, type, resource});
        return false;
    });
    for (const Resource &resource : wanted)
    {
        const uint16_t memory = Read(*this, 0, resource);
        Store16(Field(*this, resource, ResourceHandle), memory);
    }
}

void AddResourceFunctions(Exports &table)
{
    table.Add(0, "ResourceHandlerDefault", DefaultHandler);
    table.Add(60, "FINDRESOURCE", FindResource);
    table.Add(61, "LOADRESOURCE", LoadResource);
    table.AddAlsoInCx(62, "LOCKRESOURCE", LockResource);
    table.Add(63, "FREERESOURCE", FreeResource);
    table.Add(64, "ACCESSRESOURCE", AccessResource);
    table.AddAlsoInCx(65, "SIZEOFRESOURCE", SizeofResource);
    table.Add(66, "ALLOCRESOURCE", AllocResource);
    table.Add(67, "SETRESOURCEHANDLER", SetResourceHandler);
    table.Add(168, "DIRECTRESALLOC", DirectResAlloc);
}

} // namespace neo3x
