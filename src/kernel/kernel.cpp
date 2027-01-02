// SPDX-License-Identifier: GPL-2.0-or-later
#include "kernel/kernel.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "cpu/instruction.h"
#include "cpu/ldt.h"
#include "cpu/native_cpu.h"
#include "dos/disk.h"
#include "drivers/devices.h"
#include "drivers/drivers.h"
#include "kernel/exports.h"
#include "kernel/global_heap.h"
#include "kernel/local_heap.h"
#include "kernel/module.h"
#include "kernel/ne_builder.h"
#include "kernel/profile.h"
#include "kernel/task.h"
#include "winsock/winsock.h"

namespace neo3x
{

namespace
{

// KERNEL's own data segment
constexpr unsigned RecoveryTable = 0x10, ErrorMode = 0x18, ScratchText = 0x20, ScratchSize = 0x1e0,
                   StackBottom = 0x200, StackTop = 0x2200, InterruptStackSize = 0x1000,
                   Notices = StackTop + Kernel::InterruptLevels * InterruptStackSize, NoticesSize = 0x20,
                   DataSize = Notices + NoticesSize;
// Where a data segment says how far its stack reaches
constexpr unsigned StackLimitWord = 0x0a, StackLowestWord = 0x0c, StackStartWord = 0x0e;

constexpr const char *KernelPath = "C:\\WINDOWS\\SYSTEM\\KRNL386.EXE"; // the file it stands for
constexpr unsigned GeneralFault = 0x666; // the signal for it

uint16_t LocalNotifyDefault(Kernel &kernel, uint16_t message, uint16_t, uint16_t argument)
{
    return LocalHeap(kernel, kernel.guest.cpu.registers.ds).DefaultNotify(message, argument);
}

void FaultReturn(Kernel &kernel) { kernel.ReturnFromFault(); }

void BreakReturn(Kernel &) {}

} // namespace

Kernel::Kernel(const std::filesystem::path &drive_c, const Devices &devices)
    : dos(guest, drive_c), drivers(new Drivers(*this, devices)), settings(new Settings(*this))
{
    dos.on_disk_error = [this](unsigned drive, DosError error) { return AskForDisk(drive, error); };
    dos.on_change = [this](const std::string &path) { settings->Forget(path); };
}
Kernel::~Kernel() = default;


uint16_t Kernel::NewSelector(const Segment &segment)
{
    const unsigned slot = guest.ldt.Allocate();
    std::string error;
    if (slot && guest.ldt.Set(slot, segment, error))
        return Ldt::Selector(slot);
    guest.ldt.Clear(slot);
    return 0;
}

uint16_t Kernel::AddStub(BuiltInModule &built, const Function &function)
{
    const auto offset = uint16_t(built.code.size());
    built.code.resize(built.code.size() + Guest::StubSize);
    Guest::WriteStub(&built.code[offset], guest.AddFunction(function));
    return offset;
}

void Kernel::AddStubs(BuiltInModule &built, const Exports &functions)
{
    for (const Export &one : functions.All())
    {
        if (!one.serve)
        {
            built.exports.push_back({one.ordinal, one.name, Module::ConstantSegment, one.constant});
            continue;
        }
        const uint16_t offset =
            AddStub(built, {one.name.c_str(), one.argument_bytes, [this, &one, module = built.name](Call &call) {
                                const size_t number = calls.Begin(module, one, call);
                                if (trace)
                                    TraceCall(calls.Of(number));
                                one.serve(*this, call);
                                calls.End(number, guest);
                                if (trace)
                                    TraceResult(module, one);
                            }});
        if (one.ordinal)
            built.exports.push_back({one.ordinal, one.name, BuiltInModule::CodeSegment, offset});
        else
            built.internal[one.name] = offset;
    }
}

Module *Kernel::LoadBuiltIn(const BuiltInModule &built, const std::string &path)
{
    uint16_t failed = 0;
    Module *module = AddModule(path, built.File(), failed);
    if (!module || failed || !NewInstance(*module) || !LoadSegment(*module, BuiltInModule::CodeSegment))
        return nullptr;
    LoadPreloadedResources(*module);
    Store16(Table(*module) + table::Usage, 1);
    return module;
}

BuiltInModule Kernel::MakeBuiltIn(const std::string &name, void (*add)(Exports &))
{
    exports.emplace_back();
    add(exports.back());
    BuiltInModule built;
    built.name = name;
    built.data.resize(16, 0);
    AddStubs(built, exports.back());
    return built;
}

bool Kernel::AddBuiltIn(const std::string &name, const std::string &path, bool resources, void (*add)(Exports &))
{
    BuiltInModule built = MakeBuiltIn(name, add);
    if (resources)
        built.resources = dos.files.Contents(path);
    return LoadBuiltIn(built, path);
}

void Kernel::ReplaceFile(const std::string &name, const std::string &path, void (*add)(Exports &))
{
    replaced_files[path] = MakeBuiltIn(name, add).File();
}

bool Kernel::AddKernelModule(std::string &error)
{
    exports.emplace_back();
    Exports &functions = exports.back();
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
        functions.AddConstant(ordinal, name, selector);
        if (base == 0xf0000)
            functions.AddConstant(173, "__ROMBIOS", selector);
        if (base == 0x400)
            bios_selector = selector;
    }
    functions.Add(0, "LocalNotifyDefault", LocalNotifyDefault);
    functions.Add(0, "FaultReturn", FaultReturn);
    functions.Add(0, "BreakReturn", BreakReturn);
    AddAtomFunctions(functions);
    AddCatcherFunctions(functions);
    AddFileFunctions(functions);
    AddMemoryFunctions(functions);
    AddModuleFunctions(functions);
    AddOwnLoaderFunctions(functions);
    AddProfileFunctions(functions);
    AddResourceFunctions(functions);
    AddSelectorFunctions(functions);
    AddStringFunctions(functions);
    AddSystemFunctions(functions);
    AddTaskFunctions(functions);
    AddVirtualDevices(functions);
    functions.AddConstant(178, "__WINFLAGS", WinFlags());

    BuiltInModule built;
    built.name = "KERNEL";
    built.data.resize(DataSize, 0);
    Store16(&built.data[StackLimitWord], StackBottom);
    Store16(&built.data[StackLowestWord], StackTop);
    Store16(&built.data[StackStartWord], StackTop);
    built.exports.push_back({342, "__GP", BuiltInModule::DataSegment, RecoveryTable});
    AddStubs(built, functions);
    const auto first_vector = uint16_t(built.code.size());
    for (unsigned number = 0; number < default_vectors.size(); ++number)
        AddStub(built, {"interrupt", 0, [this, number](Call &) {
                            // The caller's flags are still on the stack, as for IRET.
                            Registers &r = guest.cpu.registers;
                            if (const uint8_t *flags = guest.At(FarPointer(r.ss, r.sp()), 2))
                                Registers::Low(r.eflags, Load16(flags));
                            Registers::Low(r.esp, uint16_t(r.sp() + 2));
                            DefaultInterrupt(number, r);
                        }});

    const auto first_fault = uint16_t(built.code.size());
    for (unsigned number = 0; number < default_fault_handlers.size(); ++number)
        AddStub(built, {"fault", 0, [this, number](Call &) {
                            // Below SP is the address that the stub took from the stack.
                            const uint16_t error = LeaveFaultHandler(uint16_t(guest.cpu.registers.sp() - 4));
                            DefaultFault({Event::Exception, number, error, 0, 0});
                        }});

    const Module *module = LoadBuiltIn(built, KernelPath);
    if (!module)
    {
        error = "there is no memory for neo3x's own KERNEL";
        return false;
    }
    data_selector = InstanceOf(*module) | 1;
    const auto code = uint16_t(Load16(SegmentEntry(*module, BuiltInModule::CodeSegment) + table::Handle) | 1);
    default_local_notify = FarPointer(code, built.internal.at("LocalNotifyDefault"));
    default_resource_handler = FarPointer(code, built.internal.at("ResourceHandlerDefault"));
    default_signal_handler = FarPointer(code, built.internal.at("SignalHandlerDefault"));
    for (unsigned number = 0; number < default_vectors.size(); ++number)
        vectors[number] = default_vectors[number] = FarPointer(code, first_vector + number * Guest::StubSize);
    constexpr unsigned FloppyTable = 0x1e; // no function, but data
    vectors[FloppyTable] = default_vectors[FloppyTable] = dos.DriveTable();
    for (unsigned number = 0; number < default_fault_handlers.size(); ++number)
        fault_handlers[number] = default_fault_handlers[number] = FarPointer(code, first_fault + number * Guest::StubSize);
    fault_return = FarPointer(code, built.internal.at("FaultReturn"));
    break_return = FarPointer(code, built.internal.at("BreakReturn"));
    KeepDeviceFunctions(built.internal, code);
    catcher_return = FarPointer(code, built.internal.at("CatcherReturned"));
    end_itself = FarPointer(code, built.internal.at("EndItself"));
    own_loader_functions = {FarPointer(code, built.internal.at("MyAlloc")), FarPointer(code, built.internal.at("EntryAddrProc"))};
    return true;
}

uint16_t Kernel::AddEnvironment(const std::vector<std::string> &variables, const std::string &program)
{
    std::string text, ignored;
    for (const std::string &variable : variables)
        text += variable + '\0';
    text += '\0';
    text += std::string("\1\0", 2) + program + '\0';
    GlobalHeap::Block *block = heap.Allocate(uint32_t(text.size()), 0, kernel_psp, true);
    if (!block)
        return 0;
    std::memcpy(heap.Data(*block), text.data(), text.size());
    // Its selector reaches as far as that of a segment of DOS. A setup program reads 512 bytes from each variable on.
    const Segment *const own = guest.ldt.Find(block->selector);
    return own && guest.ldt.Set(Ldt::Slot(block->selector), {own->base, 0xffff}, ignored) ? block->selector : uint16_t(0);
}

bool Kernel::SetUp(std::string &error)
{
    if (!guest.Create(error) || !AddKernelModule(error))
        return false;
    first_fpu = guest.cpu.fpu;
    dos.follows_ticks = !enhanced;
    dos.has_share = enhanced;
    GlobalHeap::Block *prefix = heap.Allocate(psp::Size, GlobalHeap::ZeroInit, 0, true);
    if (!prefix)
        return false;
    kernel_psp = prefix->owner = prefix->selector;
    environment = AddEnvironment(DosVariables(), KernelPath);
    uint8_t *const own = heap.Data(*heap.Find(kernel_psp));
    Store16(own, 0x20cd); // INT 20h
    Store16(own + psp::Environment, environment);
    dos.AddProcess(kernel_psp, nullptr).place.directory = std::string(WindowsDirectory).substr(3);
    dos.Select(kernel_psp);

    guest.on_interrupt = [this](Guest &, unsigned number) { return Interrupt(number); };
    guest.on_not_present = [this](Guest &, uint16_t selector) {
        return SegmentMissing(selector) || Fault({Event::NotPresent, 11, selector & ~3u, selector, 0});
    };
    guest.on_exception = [this](Guest &, const Event &event) { return LoadBiosSelector(event) || ServePort(event) || ServeCoprocessor(event) || Fault(event); };
    guest.on_break = [this](Guest &) { return drivers->Interrupt(), true; };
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
    ReplaceFile("TOOLHELP", "TOOLHELP.DLL", AddToolhelp);
    // Windows has none itself. Where programs look for it, and in place of one that they bring
    constexpr const char *WinsockFile = "WINSOCK.DLL";
    ReplaceFile("WINSOCK", WinsockFile, AddWinsock);
    replaced_files[std::string(SystemDirectory) + "\\" + WinsockFile] = replaced_files[WinsockFile];
    return drivers->Start(error);
}

bool Kernel::Run(const std::string &program, std::string &error)
{
    if (!SetUp(error))
        return false;
    UseKernelStack(guest.cpu.registers);
    // The user's own choice finds the files beside it, as when Program Manager starts it.
    if (const size_t name = program.rfind('\\'); name != std::string::npos)
    {
        DosError none = NoError;
        if (const std::string folder = dos.FullPathOf(program.substr(0, std::max<size_t>(name, 3)), none); !none)
            dos.GoTo(folder);
    }
    try
    {
        Task *first = StartWindows(error) ? StartShell(program.empty() ? SystemSetting("boot", "shell", "PROGMAN.EXE") : program, error) : nullptr;
        if (!first)
            return false;
        SwitchTo(*first); // comes back when Windows ends
    }
    catch (const WindowsEnd &) // before there was a task
    {
        if (failure.empty())
            failure = "Windows ended while it started";
    }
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

void Kernel::UseInterruptStack(Registers &registers, InterruptLevel level) const
{
    UseKernelStack(registers);
    registers.esp = StackTop + (level + 1) * InterruptStackSize;
}

uint32_t Kernel::CallGuest(uint32_t function, Registers entry, std::initializer_list<uint16_t> arguments)
{
    entry.cs = uint16_t(function >> 16);
    entry.eip = function & 0xffff;
    entry.eflags &= ~Registers::Trap; // only for the program that set it
    uint32_t result = 0;
    Event failed;
    if (guest.CallFar(entry, arguments, result, failed))
        return result;
    // Not served by the handlers above: the stack is gone, or the function
    // removed the wrong number of arguments.
    Report("KERNEL called a function in " + PlaceOf(uint16_t(function >> 16), uint16_t(function)) +
           ", which did not return as it has to; " + ProgramName() + " was ended\n       " + guest.Describe(failed));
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

uint32_t Kernel::NoticeStructure(std::initializer_list<uint16_t> words, std::string_view name)
{
    const uint32_t place = FarPointer(data_selector, Notices);
    uint8_t *at = guest.At(place, NoticesSize);
    Store32(at, uint32_t(4 + words.size() * 2));
    at += 4;
    for (const uint16_t word : words)
    {
        Store16(at, word);
        at += 2;
    }
    at[name.copy(reinterpret_cast<char *>(at), 8)] = 0; // a module's name is no longer
    return place;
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
    load_failure.clear();
    const unsigned number = SegmentNumber(*module, selector);
    if (!number || !LoadSegment(*module, number))
        return false;
    NotifyLoaded(*module, number);
    return true;
}

void Exports::LoadSegmentOf(Kernel &kernel, uint32_t pointer)
{
    const auto selector = uint16_t(pointer >> 16);
    if (const Segment *const segment = kernel.guest.ldt.Find(selector); segment && !segment->present)
        kernel.SegmentMissing(selector);
}

std::array<uint8_t, LongestInstruction> Kernel::CodeAt(uint16_t selector, uint16_t offset) const
{
    std::array<uint8_t, LongestInstruction> code = {};
    for (uint8_t &byte : code)
        if (const uint8_t *const at = guest.At(FarPointer(selector, offset++), 1))
            byte = *at;
    return code;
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

// What a function for a fault finds on its stack, in words: where to return
// to, the error code, and the registers of the place that made the fault,
// which it may change.
namespace fault_frame
{
constexpr unsigned Return = 0, Error = 4, Ip = 6, Cs = 8, Flags = 10, Sp = 12, Ss = 14, Size = 16;
}

void Kernel::UseFaultStack(Registers &registers) const
{
    const Registers before = registers;
    UseInterruptStack(registers, FaultLevel);
    // A fault in a function for faults: its own frame stays.
    const uint16_t top = registers.sp();
    if ((before.ss | 3) == (registers.ss | 3) && before.sp() <= top && before.sp() > top - InterruptStackSize)
        registers.esp = before.esp;
    registers.ebp = before.ebp;
}

void Kernel::EnterFaultHandler(const Event &event, uint32_t handler)
{
    Registers &r = guest.cpu.registers;
    const Registers before = r;
    UseFaultStack(r);
    Registers::Low(r.esp, uint16_t(r.sp() - fault_frame::Size));
    uint8_t *const frame = guest.At(FarPointer(r.ss, r.sp()), fault_frame::Size);
    Store32(frame + fault_frame::Return, fault_return);
    Store16(frame + fault_frame::Error, event.error);
    Store16(frame + fault_frame::Ip, before.ip());
    Store16(frame + fault_frame::Cs, before.cs);
    Store16(frame + fault_frame::Flags, uint16_t(before.eflags));
    Store16(frame + fault_frame::Sp, before.sp());
    Store16(frame + fault_frame::Ss, before.ss);
    r.cs = uint16_t(handler >> 16);
    r.eip = handler & 0xffff;
}

// Back to the place of the fault, or where the function wants; the error code
uint16_t Kernel::LeaveFaultHandler(uint16_t at)
{
    Registers &r = guest.cpu.registers;
    const uint8_t *frame = guest.At(FarPointer(r.ss, at), fault_frame::Size);
    if (!frame)
    {
        Report(CallerPlace() + " was ended: it called KERNEL's function for a fault, but there was none");
        Exit(0xff);
    }
    r.eip = Load16(frame + fault_frame::Ip);
    r.cs = Load16(frame + fault_frame::Cs);
    Registers::Low(r.eflags, Load16(frame + fault_frame::Flags));
    Registers::Low(r.esp, Load16(frame + fault_frame::Sp));
    r.ss = Load16(frame + fault_frame::Ss);
    return Load16(frame + fault_frame::Error);
}

// The stub took the error code and IP from the stack as if they were its
// return address.
void Kernel::ReturnFromFault() { LeaveFaultHandler(uint16_t(guest.cpu.registers.sp() - 8)); }

bool Kernel::Fault(const Event &event)
{
    // A fault that KERNEL, USER or GDI expect is not told.
    const Registers &r = guest.cpu.registers;
    return (event.kind == Event::Exception && !RecoveryOffset(r.cs, r.ip()) && GiveToCatcher(event.number, uint16_t(event.error), 0)) ||
           FaultUncaught(event);
}

bool Kernel::FaultUncaught(const Event &event)
{
    const uint32_t handler = event.number < fault_handlers.size() ? fault_handlers[event.number] : 0;
    if ((event.kind != Event::Exception && event.kind != Event::NotPresent) || !handler ||
        handler == default_fault_handlers[event.number] || !guest.At(handler, 1))
        return DefaultFault(event);
    EnterFaultHandler(event, handler);
    return true;
}

bool Kernel::DefaultFault(const Event &event)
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
    if (ShowFault(event))
        return true;
    if (event.kind == Event::Exception && event.number == 0)
        Exit(0); // "Divide By Zero or Overflow Error"
    if (current)
        CallSafely([&] { Signal(*current, GeneralFault, TaskEnd::AfterFault); });
    Exit(TaskEnd::AfterFault);
}

} // namespace neo3x
