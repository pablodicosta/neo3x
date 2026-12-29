// SPDX-License-Identifier: GPL-2.0-or-later
#include "kernel/kernel.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>

#include "cpu/bytes.h"
#include "kernel/local_heap.h"
#include "kernel/ne_builder.h"
#include "kernel/profile.h"

namespace neo3x
{

namespace
{

// KERNEL's own data segment
constexpr unsigned RecoveryTable = 0x10, ErrorMode = 0x18, ScratchText = 0x20, ScratchSize = 0x1e0,
                   StackBottom = 0x200, StackTop = 0x2200;
// Where a data segment says how far its stack reaches
constexpr unsigned StackLimitWord = 0x0a, StackLowestWord = 0x0c, StackStartWord = 0x0e;

constexpr const char *KernelPath = "C:\\WINDOWS\\SYSTEM\\KRNL386.EXE"; // the file it stands for
// WIN.COM leaves blanks for the switches it took.
constexpr CommandLine ShellCommandLine = {4, ' ', ' ', ' ', ' '};
constexpr unsigned GeneralFault = 0x666; // the signal for it

uint16_t LocalNotifyDefault(Kernel &kernel, uint16_t message, uint16_t, uint16_t argument)
{
    return LocalHeap(kernel, kernel.guest.cpu.registers.ds).DefaultNotify(message, argument);
}

} // namespace

Kernel::Kernel(std::filesystem::path drive_c) : dos(guest, std::move(drive_c)), settings(new Settings(*this)) {}
Kernel::~Kernel() = default;

void Kernel::Report(const std::string &text) const { std::fprintf(stderr, "neo3x: %s\n", text.c_str()); }

uint16_t Kernel::NewSelector(const Segment &segment)
{
    const unsigned slot = guest.ldt.Allocate();
    std::string error;
    if (slot && guest.ldt.Set(slot, segment, error))
        return Ldt::Selector(slot);
    guest.ldt.Clear(slot);
    return 0;
}

bool Kernel::AddKernelModule(std::string &error)
{
    // Selectors of fixed places in the first megabyte
    static constexpr struct
    {
        unsigned ordinal;
        const char *name;
        uint32_t base;
    } fixed[] = {{183, "__0000H", 0},       {193, "__0040H", 0x400},   {174, "__A000H", 0xa0000}, {181, "__B000H", 0xb0000},
                 {182, "__B800H", 0xb8000}, {195, "__C000H", 0xc0000}, {179, "__D000H", 0xd0000}, {190, "__E000H", 0xe0000},
                 {194, "__F000H", 0xf0000}};
    for (const auto &[ordinal, name, base] : fixed)
    {
        Segment segment;
        segment.base = base;
        segment.limit = 0xffff;
        const uint16_t selector = NewSelector(segment);
        exports.AddConstant(ordinal, name, selector);
        if (base == 0xf0000)
            exports.AddConstant(173, "__ROMBIOS", selector);
    }
    exports.Add(0, "LocalNotifyDefault", LocalNotifyDefault);
    AddAtomFunctions(exports);
    AddFileFunctions(exports);
    AddMemoryFunctions(exports);
    AddModuleFunctions(exports);
    AddProfileFunctions(exports);
    AddResourceFunctions(exports);
    AddSelectorFunctions(exports);
    AddStringFunctions(exports);
    AddSystemFunctions(exports);
    AddTaskFunctions(exports);

    BuiltInModule built;
    built.name = "KERNEL";
    built.data.resize(StackTop, 0);
    Store16(&built.data[StackLimitWord], StackBottom);
    Store16(&built.data[StackLowestWord], StackTop);
    Store16(&built.data[StackStartWord], StackTop);
    built.exports.push_back({342, "__GP", BuiltInModule::DataSegment, RecoveryTable});
    const auto add_stub = [&](const Function &function) {
        const auto offset = uint16_t(built.code.size());
        built.code.resize(built.code.size() + Guest::StubSize);
        Guest::WriteStub(&built.code[offset], guest.AddFunction(function));
        return offset;
    };
    const std::map<std::string, uint32_t *> internal = {{"LocalNotifyDefault", &default_local_notify},
                                                        {"ResourceHandlerDefault", &default_resource_handler},
                                                        {"SignalHandlerDefault", &default_signal_handler}};
    for (const Export &one : exports.All())
    {
        if (!one.serve)
        {
            built.exports.push_back({one.ordinal, one.name, Module::ConstantSegment, one.constant});
            continue;
        }
        const uint16_t offset = add_stub(
            {one.name.c_str(), one.argument_bytes, [this, &serve = one.serve](Call &call) { serve(*this, call); }});
        if (one.ordinal)
            built.exports.push_back({one.ordinal, one.name, BuiltInModule::CodeSegment, offset});
        else
            *internal.at(one.name) = offset;
    }
    const auto first_vector = uint16_t(built.code.size());
    for (unsigned number = 0; number < default_vectors.size(); ++number)
        add_stub({"interrupt", 0, [this, number](Call &) {
                      // The caller's flags are still on the stack, as for IRET.
                      Registers &r = guest.cpu.registers;
                      if (const uint8_t *flags = guest.At(FarPointer(r.ss, r.sp()), 2))
                          Registers::Low(r.eflags, Load16(flags));
                      Registers::Low(r.esp, uint16_t(r.sp() + 2));
                      DefaultInterrupt(number, r);
                  }});

    uint16_t failed = 0;
    Module *module = AddModule(KernelPath, built.File(), failed);
    if (!module || failed || !NewInstance(*module) || !LoadSegment(*module, BuiltInModule::CodeSegment))
    {
        error = "no room for KERNEL";
        return false;
    }
    Store16(Table(*module) + table::Usage, 1);
    data_selector = InstanceOf(*module) | 1;
    const auto code = uint16_t(Load16(SegmentEntry(*module, BuiltInModule::CodeSegment) + table::Handle) | 1);
    for (const auto &[name, function] : internal)
        *function = FarPointer(code, *function);
    for (unsigned number = 0; number < default_vectors.size(); ++number)
        vectors[number] = default_vectors[number] = FarPointer(code, first_vector + number * Guest::StubSize);
    return true;
}

uint16_t Kernel::AddEnvironment(std::initializer_list<std::string> variables, const std::string &program)
{
    std::string text;
    for (const std::string &variable : variables)
        text += variable + '\0';
    text += '\0';
    text += std::string("\1\0", 2) + program + '\0';
    GlobalHeap::Block *block = heap.Allocate(uint32_t(text.size()), 0, kernel_psp, true);
    if (!block)
        return 0;
    std::memcpy(heap.Data(*block), text.data(), text.size());
    return block->selector;
}

bool Kernel::SetUp(std::string &error)
{
    if (!guest.Create(error) || !AddKernelModule(error))
        return false;
    first_fpu = guest.cpu.fpu;
    GlobalHeap::Block *prefix = heap.Allocate(psp::Size, GlobalHeap::ZeroInit, 0, true);
    if (!prefix)
        return false;
    kernel_psp = prefix->owner = prefix->selector;
    environment = AddEnvironment({std::string("PATH=") + WindowsDirectory, std::string("TEMP=") + WindowsDirectory + "\\TEMP",
                                  std::string("windir=") + WindowsDirectory},
                                 KernelPath);
    uint8_t *const own = heap.Data(*heap.Find(kernel_psp));
    Store16(own, 0x20cd); // INT 20h
    Store16(own + psp::Environment, environment);
    dos.AddProcess(kernel_psp, nullptr).place.directory = std::string(WindowsDirectory).substr(3);
    dos.Select(kernel_psp);

    guest.on_interrupt = [this](Guest &, unsigned number) { return Interrupt(number); };
    guest.on_not_present = [this](Guest &, uint16_t selector) {
        return SegmentMissing(selector) || Fault({Event::NotPresent, 11, selector & ~3u, selector, 0});
    };
    guest.on_exception = [this](Guest &, const Event &event) { return Fault(event); };
    heap.may_discard = [this](GlobalHeap::Block &block) {
        // The function of the task that owns the block decides, in whatever
        // task is running.
        const Task *owner = TaskOfPsp(block.owner);
        const uint32_t function = owner ? Load32(Database(*owner) + tdb::NotifyFunction) : 0;
        if (!function)
            return true;
        Registers entry = guest.cpu.registers;
        entry.ds = entry.es = entry.ss;
        return uint16_t(CallGuest(function, entry, {block.Handle()})) != 0;
    };
    return true;
}

bool Kernel::Run(const std::string &program, std::string &error)
{
    if (!SetUp(error))
        return false;
    UseKernelStack(guest.cpu.registers);
    Module *module = nullptr;
    std::vector<Module *> to_start;
    const uint16_t result = Load(program, false, module, to_start);
    if (result)
    {
        error = "cannot load " + program + ": error " + std::to_string(result);
        return false;
    }
    if (module->library)
    {
        error = program + " is a library";
        return false;
    }
    bool started = false;
    CallSafely([&] { started = Start(to_start); });
    Task *first = started ? AddTask(*module, InstanceOf(*module), ShellCommandLine, 1, 0) : nullptr;
    if (!first)
    {
        error = "a library of " + program + " did not start";
        return false;
    }
    SwitchTo(*first); // comes back when Windows ends
    FreeEndedTasks();
    error = failure;
    return error.empty();
}

void Kernel::UseKernelStack(Registers &registers) const
{
    registers.ss = data_selector;
    registers.esp = StackTop;
    registers.ebp = 0;
}

uint32_t Kernel::CallGuest(uint32_t function, Registers entry, std::initializer_list<uint16_t> arguments)
{
    entry.cs = uint16_t(function >> 16);
    entry.eip = function & 0xffff;
    uint32_t result = 0;
    Event failed;
    if (guest.CallFar(entry, arguments, result, failed))
        return result;
    // Not served by the handlers above: the stack is gone, or the function
    // removed the wrong number of arguments.
    Report("a function that KERNEL called did not come back: " + guest.Describe(failed));
    Exit(0xff);
}

// Runs a step of ending something, which must go on if the guest's part of it
// ends or faults.
void Kernel::CallSafely(const std::function<void()> &step) const
{
    try
    {
        step();
    }
    catch (const TaskEnd &)
    {
    }
}

uint32_t Kernel::ErrorModeByte() const { return FarPointer(data_selector, ErrorMode); }

uint32_t Kernel::Scratch(std::string_view text)
{
    text = text.substr(0, ScratchSize - 1);
    uint8_t *const at = guest.At(FarPointer(data_selector, ScratchText), ScratchSize);
    std::memcpy(at, text.data(), text.size());
    at[text.size()] = 0;
    return FarPointer(data_selector, ScratchText);
}

void Kernel::Exit(uint16_t exit_value) { throw TaskEnd{exit_value}; }

void Kernel::ExitKernel(uint16_t code)
{
    exit_code = code;
    throw WindowsEnd{};
}

bool Kernel::SegmentMissing(uint16_t selector)
{
    const GlobalHeap::Block *block = heap.Find(selector);
    Module *module = block ? ModuleOf(selector) : nullptr;
    if (!module)
        return false;
    for (unsigned number = 1; const uint8_t *entry = SegmentEntry(*module, number); ++number)
        if (Load16(entry + table::Handle) == block->Handle())
            return LoadSegment(*module, number);
    return false;
}

// Some modules load pointers without a check and list, in `__GP`, the places
// where that may fault and where to go on: rows of code selector, first offset,
// offset after the last, offset to go on at.
uint16_t Kernel::RecoveryOffset(uint16_t code_selector, uint16_t offset) const
{
    static constexpr const char *with_table[] = {"KERNEL", "USER", "GDI", "DISPLAY", "MMSYSTEM", "PENWIN"};
    const Module *module = ModuleOf(code_selector);
    if (!module || std::find(std::begin(with_table), std::end(with_table), module->name) == std::end(with_table))
        return 0;
    const uint32_t rows = EntryPoint(*module, "__GP");
    for (uint32_t row = rows; rows; row += 8)
    {
        const uint8_t *at = guest.At(row, 8);
        if (!at || !Load16(at))
            return 0;
        if ((Load16(at) | 7) == (code_selector | 7) && offset >= Load16(at + 2) && offset < Load16(at + 4))
            return Load16(at + 6);
    }
    return 0;
}

bool Kernel::Fault(const Event &event)
{
    Registers &r = guest.cpu.registers;
    if (const uint16_t recovery = RecoveryOffset(r.cs, r.ip()))
    {
        // The code there finds the error code and the address on its stack.
        if (uint8_t *stack = guest.At(FarPointer(r.ss, uint16_t(r.sp() - 4)), 4))
        {
            Store16(stack, r.ip());
            Store16(stack + 2, event.error);
            Registers::Low(r.esp, uint16_t(r.sp() - 4));
            r.eip = recovery;
            return true;
        }
    }
    if (event.kind == Event::Exception && event.number < 8 && HasHandler(event.number))
    {
        EnterHandler(Vector(event.number));
        return true;
    }
    const Module *module = ModuleOf(r.cs);
    Report((current ? current->module->name : "KERNEL") + " in " +
           (module ? std::string(module->FileName()) : "unknown code") + ": " + guest.Describe(event));
    if (event.kind == Event::Exception && event.number == 0)
        Exit(0); // "Divide By Zero or Overflow Error"
    if (current)
        CallSafely([&] { Signal(*current, GeneralFault, 0xffff); });
    Exit(0xffff);
}

} // namespace neo3x
