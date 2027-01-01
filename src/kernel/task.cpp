// SPDX-License-Identifier: GPL-2.0-or-later
// Tasks: how they begin, take turns and end. The rules are in docs/KERNEL.md,
// "Which task runs next".
#include "kernel/task.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <sys/mman.h>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/ldt.h"
#include "cpu/native_cpu.h"
#include "kernel/exports.h"
#include "kernel/global_heap.h"
#include "kernel/kernel.h"
#include "kernel/local_heap.h"
#include "kernel/module.h"
#ifdef __SANITIZE_ADDRESS__
#include <sanitizer/common_interface_defs.h>
#endif

namespace neo3x
{

namespace
{

constexpr size_t HostStackSize = 256 * 1024;
constexpr uint16_t FirstControlWord = 0x037f;
constexpr int FirstPriority = -32, LastPriority = 15;
constexpr unsigned EndSignal = 0x20;

// The start of a data segment
constexpr unsigned SavedSp = 2, SavedSs = 4, StackLimit = 0x0a, StackLowest = 0x0c, StackStart = 0x0e;
constexpr unsigned StackReserve = 0x96; // for interrupts

// AddressSanitizer has to know which stack is in use; else it takes what an
// exception left behind on a task's stack for errors.
#ifdef __SANITIZE_ADDRESS__
const void *main_stack = nullptr;
size_t main_stack_size = 0;
void LeaveStackFor(const Task *next)
{
    __sanitizer_start_switch_fiber(nullptr, next ? next->host_stack : main_stack, next ? HostStackSize : main_stack_size);
}
void ArriveOnStack()
{
    const void *before;
    size_t size;
    __sanitizer_finish_switch_fiber(nullptr, &before, &size);
    if (!main_stack) // the first switch of all comes from there
        main_stack = before, main_stack_size = size;
}
#else
void LeaveStackFor(const Task *) {}
void ArriveOnStack() {}
#endif

int PriorityOf(const uint8_t *database) { return int8_t(database[tdb::Priority]); }

// The free thunks of a block are a list: each place, thunk + 6, holds the next.
constexpr unsigned ThunkSize = 8, ThunkLink = 6, ThunksInBlock = 7, ThunkBlockSize = 0x40;
constexpr unsigned NextBlock = 0, BlockMark = 2, FirstFree = 6, FirstThunk = 8;

void MakeThunkBlock(uint8_t *segment, unsigned block)
{
    std::memset(segment + block, 0, ThunkBlockSize);
    std::memcpy(segment + block + BlockMark, "PT", 2);
    unsigned link = block + FirstFree;
    for (unsigned i = 0; i < ThunksInBlock; ++i)
    {
        const unsigned place = block + FirstThunk + i * ThunkSize + ThunkLink;
        Store16(segment + link, place);
        link = place;
    }
}

} // namespace

Task *Kernel::FindTask(uint16_t handle) const
{
    if (!handle)
        return current;
    const auto found =
        std::find_if(tasks.begin(), tasks.end(), [&](const Task *task) { return (task->handle | 7) == (handle | 7); });
    return found == tasks.end() ? nullptr : *found;
}

Task *Kernel::TaskOfPsp(uint16_t handle) const
{
    const auto found = std::find_if(tasks.begin(), tasks.end(), [&](const Task *task) { return task->psp == handle; });
    return found == tasks.end() ? nullptr : *found;
}

void Kernel::LinkTasks()
{
    for (size_t i = 0; i < tasks.size(); ++i)
        Store16(Database(*tasks[i]) + tdb::Next, i + 1 < tasks.size() ? tasks[i + 1]->handle : 0);
}

void Kernel::Remove(Task &task)
{
    tasks.erase(std::remove(tasks.begin(), tasks.end(), &task), tasks.end());
    LinkTasks();
}

// Before or behind the others of its priority
void Kernel::Insert(Task &task, bool in_front)
{
    const int priority = PriorityOf(Database(task));
    const auto place = std::find_if(tasks.begin(), tasks.end(), [&](const Task *other) {
        const int others = PriorityOf(Database(*other));
        return in_front ? others >= priority : others > priority;
    });
    tasks.insert(place, &task);
    LinkTasks();
}

void Kernel::SetPriority(Task &task, int priority)
{
    Database(task)[tdb::Priority] = uint8_t(std::clamp(priority, FirstPriority, LastPriority));
    Remove(task);
    Insert(task, false);
}

Task *Kernel::AddTask(Module &module, uint16_t instance, const CommandLine &tail, uint16_t show, uint16_t own_environment)
{
    // Another instance of the program, the one that started last
    uint16_t previous = 0;
    for (const Task *other : tasks)
        if (other->module == &module && other->instance != instance)
            previous = other->instance;
    GlobalHeap::Block *block = heap.Allocate(tdb::Size + psp::Size, GlobalHeap::ZeroInit, 0, true);
    if (!block)
        return nullptr;
    block->owner = block->selector;
    Segment segment;
    segment.base = block->address + tdb::Size;
    segment.limit = psp::Size - 1;
    auto task = new Task;
    task->handle = block->selector;
    task->module = &module;
    task->instance = instance;
    task->psp = NewSelector(segment);
    segment.base = block->address;
    segment.code = true;

    const uint8_t *header = Table(module);
    const uint16_t version = Load16(header + table::ExpectedVersion);
    const uint16_t place = current ? current->psp : kernel_psp;
    dos.AddProcess(task->psp, dos.current);
    uint8_t *const database = Database(*task), *const prefix = Prefix(*task);
    Store16(database + tdb::Self, task->handle);
    Store16(database + tdb::Events, 1);
    Store16(database + tdb::ControlWord, FirstControlWord);
    Store16(database + tdb::ExpectedVersion, version);
    Store16(database + tdb::Instance, instance);
    Store16(database + tdb::ModuleHandle, module.handle);
    Store16(database + tdb::Parent, current ? current->handle : 0);
    Store16(database + tdb::Psp, task->psp);
    Store16(database + tdb::CodeAlias, NewSelector(segment));
    MakeThunkBlock(database, tdb::Thunks);
    std::memcpy(database + tdb::ModuleName, module.name.data(), std::min<size_t>(module.name.size(), 8));
    std::memcpy(database + tdb::Mark, "TD", 2);
    Store32(database + tdb::SignalHandler, default_signal_handler);
    SetUpVectors(*task);

    Store16(prefix, 0x20cd); // INT 20h
    Store16(prefix + psp::Parent, place);
    std::memset(prefix + psp::Handles, 0xff, Dos::FirstHandles);
    for (unsigned i = 0; i < Dos::StandardHandles; ++i)
        prefix[psp::Handles + i] = uint8_t(i);
    Store16(prefix + psp::Environment, own_environment ? own_environment : environment);
    Store16(prefix + psp::HandleCount, Dos::FirstHandles);
    Store32(prefix + psp::HandlePointer, FarPointer(task->psp, psp::Handles));
    Store16(prefix + psp::ShowBlock, 2);
    Store16(prefix + psp::ShowCommand, show);
    std::memset(prefix + psp::SecondName + 1, ' ', 11);
    std::copy(tail.begin(), tail.end(), prefix + psp::CommandLine);

    // The registers a program starts with
    const uint8_t *start = SegmentEntry(module, Load16(header + table::StartSegment));
    const uint8_t *data = SegmentEntry(module, Load16(header + table::DataSegment));
    const uint16_t stack = Load16(header + table::StackSize);
    Registers &r = task->registers;
    r.eflags = 0x202;
    r.cs = start ? uint16_t(Load16(start + table::Handle) | 1) : uint16_t(0);
    r.eip = Load16(header + table::StartIp);
    r.ds = instance | 1;
    r.es = task->psp;
    r.ebx = stack;
    r.ecx = Load16(header + table::HeapSize);
    r.esi = previous;
    r.edi = instance;
    // The stack begins where the program's file or its own loader says, or else above the data.
    const uint8_t *const stack_segment = SegmentEntry(module, Load16(header + table::StackSegment));
    r.ss = stack_segment && stack_segment != data ? uint16_t(Load16(stack_segment + table::Handle) | 1) : r.ds;
    r.esp = Load16(header + table::StackPointer);
    if (!r.esp && data)
        r.esp = uint16_t((Load16(data + table::Room) + stack) & ~1);
    Store16(database + tdb::StackSegment, r.ss);
    Store16(database + tdb::StackPointer, r.sp());
    task->fpu = first_fpu;

    task->host_stack = mmap(nullptr, HostStackSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_STACK, -1, 0);
    getcontext(&task->context);
    task->context.uc_stack.ss_sp = task->host_stack;
    task->context.uc_stack.ss_size = HostStackSize;
    task->context.uc_link = nullptr;
    const auto self = reinterpret_cast<uintptr_t>(this);
    makecontext(&task->context, reinterpret_cast<void (*)()>(TaskMain), 2, unsigned(self >> 32), unsigned(self));

    Insert(*task, true);
    return task;
}

// The first function a program calls: gives it its local heap, its command
// line, and starts its libraries.
void Kernel::InitTask(Registers &r)
{
    if (!current)
        return;
    TellUserOfFirstTask();
    std::vector<Module *> to_start;
    to_start.swap(current->to_start);
    if (!Start(to_start))
    {
        Report(ProgramName() + " was ended at its start: " + load_failure);
        Exit(0xf0);
    }
    if (uint8_t *data = guest.At(FarPointer(r.ds, 0), 16))
    {
        const auto limit = uint16_t(r.sp() - r.bx() + StackReserve);
        Store16(data + StackLimit, limit);
        Store16(data + StackLowest, r.sp());
        Store16(data + StackStart, r.sp());
        if (r.cx())
            LocalHeap(*this, r.ds, true).Init(0, r.cx());
        Registers::Low(r.ecx, limit);
    }
    uint8_t *prefix = Prefix(*current);
    unsigned at = psp::CommandLine;
    if (prefix[at]) // otherwise the line is empty, whatever comes after the length
    {
        ++at;
        while (at < psp::Size - 1 && (prefix[at] == ' ' || prefix[at] == '\t'))
            ++at;
        uint8_t *const end = std::find(prefix + at, prefix + psp::Size, '\r');
        if (end != prefix + psp::Size)
            *end = 0;
    }
    r.es = current->psp;
    Registers::Low(r.eax, current->psp);
    Registers::Low(r.ebx, uint16_t(at));
    Registers::Low(r.edx, Load16(prefix + psp::ShowCommand));
    // One word stays on the stack.
    if (uint8_t *stack = guest.At(FarPointer(r.ss, uint16_t(r.sp() - 2)), 2))
        Store16(stack, 0);
    Registers::Low(r.esp, uint16_t(r.sp() - 2));
    Registers::Low(r.ebp, r.sp()); // the last frame for a stack trace
}

// The task that shall run next, or null if none has an event.
Task *Kernel::NextTask()
{
    const auto ready = [&](const Task *task) { return task && Load16(Database(*task) + tdb::Events); };
    if (current && locked_task == current->handle)
        return ready(current) ? current : nullptr;
    if (current)
    {
        uint8_t *const wanted = Database(*current) + tdb::YieldTo;
        const uint16_t handle = Load16(wanted);
        Store16(wanted, 0);
        if (Task *task = handle ? FindTask(handle) : nullptr; ready(task))
            return task;
    }
    const auto found = std::find_if(tasks.begin(), tasks.end(), ready);
    return found == tasks.end() ? nullptr : *found;
}

void Kernel::LockTask(uint16_t handle)
{
    locked_task = handle;
    drivers->EndAsking();
}

// The same as NextTask, but waits for it; null if nothing can send any event.
Task *Kernel::AwaitTask()
{
    Task *next = NextTask();
    if (next)
        return next;
    guest.cpu.interrupts_enabled = true;
    TellUserIdle();
    drivers->input->SetResting(true);
    while (!(next = NextTask()) && drivers->CanInterrupt())
        drivers->Wait();
    drivers->input->SetResting(false);
    return next;
}

void Kernel::SwitchTo(Task &task)
{
    Task *const from = current;
    ucontext_t &leave = from ? from->context : main_context;
    if (from && FindTask(from->handle))
        Notify(Notice::TaskOut);
    if (from)
    {
        from->registers = guest.cpu.registers;
        from->fpu = guest.cpu.fpu;
        if (FindTask(from->handle))
        {
            Store16(Database(*from) + tdb::StackPointer, from->registers.sp());
            Store16(Database(*from) + tdb::StackSegment, from->registers.ss);
        }
    }
    Remove(task);
    Insert(task, false);
    current = &task;
    dos.Select(task.psp);
    guest.cpu.registers = task.registers;
    guest.cpu.fpu = task.fpu;
    LeaveStackFor(&task);
    swapcontext(&leave, &task.context);
    ArriveOnStack();
    FreeEndedTasks();
    if (from)
        Notify(Notice::TaskIn); // it is this task's turn again
}

void Kernel::Yield(bool wait)
{
    if (!current)
        return;
    const auto events = [this] { return Database(*current) + tdb::Events; };
    if (!wait)
        Store16(events(), Load16(events()) + 1u);
    Task *next = AwaitTask();
    if (!next)
        StopWindows(EveryTaskWaits());
    if (next != current)
        SwitchTo(*next);
    Store16(events(), Load16(events()) - 1u);
}

void Kernel::Rest()
{
    guest.cpu.interrupts_enabled = true;
    const auto events = [this] { return Database(*current) + tdb::Events; };
    Store16(events(), Load16(events()) + 1u);
    Task *const next = NextTask();
    if (next && next != current)
        SwitchTo(*next);
    else
        drivers->Wait();
    Store16(events(), Load16(events()) - 1u);
}

void Kernel::YieldTo(uint16_t handle)
{
    if (current)
        Store16(Database(*current) + tdb::YieldTo, handle);
    Yield(false);
}

void Kernel::Signal(const Task &task, uint16_t code, uint16_t exit_value)
{
    const uint8_t *database = Database(task);
    const uint32_t function = Load32(database + tdb::SignalFunction);
    if (!function)
        return;
    Registers entry = guest.cpu.registers;
    // On the program's stack: the function may let others run, and one of them
    // may end meanwhile. After a fault, or without room, on KERNEL's.
    constexpr uint16_t Room = 0x800;
    if (exit_value == TaskEnd::AfterFault || entry.sp() < Room || !guest.At(FarPointer(entry.ss, uint16_t(entry.sp() - Room)), Room))
        UseKernelStack(entry);
    Registers::Low(entry.ebx, code);
    CallGuest(function, entry, {task.handle, code, exit_value, task.instance, Load16(database + tdb::Queue)});
}

void Kernel::TaskMain(unsigned high, unsigned low)
{
    ArriveOnStack();
    auto *kernel = reinterpret_cast<Kernel *>(uintptr_t(high) << 32 | low);
    kernel->FreeEndedTasks();
    kernel->RunTask();
}

void Kernel::RunTask()
{
    uint16_t exit_value = 0xff;
    try
    {
        try
        {
            Notify(Notice::TaskIn);
            Notify(Notice::TaskStarts, FarPointer(guest.cpu.registers.cs, guest.cpu.registers.ip()));
            const Event event = guest.Run();
            Report(guest.Describe(event));
        }
        catch (const TaskEnd &end)
        {
            exit_value = end.exit_value;
        }
        EndTask(*current, exit_value);
    }
    catch (const WindowsEnd &)
    {
    }
    ExitWindows();
}

unsigned Kernel::CountTasks() const
{
    return unsigned(std::count_if(tasks.begin(), tasks.end(), [](const Task *task) { return !task->leaves; }));
}

void Kernel::ExitWindowsAfterLastTask()
{
    if (CountTasks())
        return;
    UseKernelStack(guest.cpu.registers);
    CallSafely([&] { ExitThroughUser(); });
    ExitWindows();
}

// Runs on the host's stack of the task. The guest's part runs on KERNEL's, but
// for the signal.
void Kernel::EndTask(Task &task, uint16_t exit_value)
{
    guest.cpu.interrupts_enabled = true;
    CallSafely([&] { Notify(Notice::TaskEnds, exit_value & 0xff); });
    listeners.Remove(task.handle);
    catchers.Remove(task.handle);
    drivers->winsock.TaskEnds(task.handle);
    // One that ends itself is not counted from here on, and gets no signal if
    // it is the last; after a fault it does.
    task.leaves = exit_value != TaskEnd::AfterFault;
    ExitWindowsAfterLastTask();
    CallSafely([&] { Signal(task, EndSignal, exit_value); });
    task.leaves = true;
    ExitWindowsAfterLastTask();
    UseKernelStack(guest.cpu.registers);
    if (locked_task == task.handle)
        LockTask(0);
    dos.Select(task.psp);
    heap.FreeOwned(task.psp);
    Remove(task);
    // The program's table keeps the data segment of an instance that lives.
    Module &module = *task.module;
    if (task.instance != module.handle && heap.Find(task.instance))
    {
        CallSafely([&] { Notify(Notice::SegmentFreed, task.instance | 1u); });
        if (GlobalHeap::Block *const data = heap.Find(task.instance))
            heap.Free(*data);
    }
    for (const Task *other : tasks)
        if (other->module == &module)
            Store16(SegmentEntry(module, Load16(Table(module) + table::DataSegment)) + table::Handle, other->instance);
    CallSafely([&] { Release(module); });
    guest.ldt.Clear(Ldt::Slot(Load16(Database(task) + tdb::CodeAlias)));
    dos.Select(kernel_psp);
    dos.RemoveProcess(task.psp);
    guest.ldt.Clear(Ldt::Slot(task.psp));
    heap.Free(*heap.Find(task.handle));
    ended.push_back(&task);
    current = nullptr;
    Task *next = nullptr;
    // A timer's function that faults has no task to end; the others go on.
    for (bool found = false; !found;)
        CallSafely([&] {
            next = AwaitTask();
            found = true;
        });
    if (!next)
        StopWindows(EveryTaskWaits());
    current = &task; // whose context the switch leaves for good
    SwitchTo(*next);
    __builtin_unreachable();
}

void Kernel::ExitWindows()
{
    UseKernelStack(guest.cpu.registers);
    user = nullptr;
    for (size_t i = 0; i < modules.size(); ++i)
        try
        {
            CallSafely([&] { CallExitFunction(*modules[i], 1); });
        }
        catch (const WindowsEnd &) // it is already ending
        {
        }
    for (Task *task : tasks)
        ended.push_back(task);
    tasks.clear();
    current = nullptr;
    LeaveStackFor(nullptr);
    setcontext(&main_context);
    __builtin_unreachable();
}

void Kernel::FreeEndedTasks()
{
    for (Task *task : ended)
    {
        munmap(task->host_stack, HostStackSize);
        delete task;
    }
    ended.clear();
}

namespace
{

Registers &Caller(Kernel &kernel) { return kernel.guest.cpu.registers; }

void InitTask(Kernel &kernel) { kernel.InitTask(Caller(kernel)); }

uint16_t WaitEvent(Kernel &kernel, uint16_t)
{
    if (!kernel.current)
        return 0;
    uint8_t *const events = kernel.Database(*kernel.current) + tdb::Events;
    if (const uint16_t count = Load16(events))
    {
        Store16(events, count - 1u);
        return 0;
    }
    kernel.Yield(true);
    return 0xff;
}

uint16_t PostEvent(Kernel &kernel, uint16_t handle)
{
    const Task *task = kernel.FindTask(handle);
    if (!task)
        return 0;
    uint8_t *const events = kernel.Database(*task) + tdb::Events;
    Store16(events, Load16(events) + 1u);
    return task->handle;
}

uint16_t OldYield(Kernel &kernel)
{
    kernel.Yield(false);
    return 0xffff;
}

uint16_t Yield(Kernel &kernel)
{
    kernel.YieldTask();
    return 0xffff;
}

uint16_t DirectedYield(Kernel &kernel, uint16_t handle)
{
    kernel.YieldTo(handle);
    return 0xffff;
}

uint16_t SetPriority(Kernel &kernel, uint16_t handle, uint16_t change)
{
    Task *task = kernel.FindTask(handle);
    if (!task)
        return 0;
    kernel.SetPriority(*task, PriorityOf(kernel.Database(*task)) + int8_t(change));
    return uint16_t(PriorityOf(kernel.Database(*task)));
}

uint16_t LockCurrentTask(Kernel &kernel, uint16_t lock)
{
    kernel.LockTask(lock && kernel.current ? kernel.current->handle : 0);
    return kernel.locked_task;
}

uint16_t IsTaskLocked(Kernel &kernel) { return kernel.locked_task; }

// Fields of the task database, which 0 as a handle gives for the running task
uint16_t Field(Kernel &kernel, uint16_t handle, unsigned offset)
{
    const Task *task = kernel.FindTask(handle);
    return task ? Load16(kernel.Database(*task) + offset) : uint16_t(0);
}

uint16_t SetField(Kernel &kernel, uint16_t handle, unsigned offset, uint16_t value)
{
    const Task *task = kernel.FindTask(handle);
    if (!task)
        return 0;
    const uint16_t old = Load16(kernel.Database(*task) + offset);
    Store16(kernel.Database(*task) + offset, value);
    return old;
}

uint32_t SetFunction(Kernel &kernel, uint16_t handle, unsigned offset, uint32_t function)
{
    const Task *task = kernel.FindTask(handle);
    if (!task)
        return 0;
    uint8_t *const at = kernel.Database(*task) + offset;
    const uint32_t old = Load32(at);
    Store32(at, function);
    return old;
}

uint16_t SetTaskQueue(Kernel &kernel, uint16_t handle, uint16_t queue)
{
    return SetField(kernel, handle, tdb::Queue, queue);
}
uint16_t GetTaskQueue(Kernel &kernel, uint16_t handle) { return Field(kernel, handle, tdb::Queue); }
void GetTaskQueueDs(Kernel &kernel) { Caller(kernel).ds = GetTaskQueue(kernel, 0); }
void GetTaskQueueEs(Kernel &kernel)
{
    kernel.drivers->AskedForInput(); // it may be that: USER looks into its queue for it
    Caller(kernel).es = GetTaskQueue(kernel, 0);
}
// The instance; also in DX, where USER takes it from
uint32_t GetTaskDs(Kernel &kernel) { return Field(kernel, 0, tdb::Instance) * 0x10001u; }

// The first task of the list in DX
uint32_t GetCurrentTask(Kernel &kernel)
{
    if (!kernel.current)
        return 0;
    const Task *first = kernel.tasks.empty() ? kernel.current : kernel.tasks.front();
    return uint32_t(first->handle) << 16 | kernel.current->handle;
}

uint32_t GetCurrentPdb(Kernel &kernel)
{
    return uint32_t(kernel.modules.empty() ? 0 : Load16(kernel.guest.At(FarPointer(kernel.CurrentPsp(), 0), psp::Size) +
                                                        psp::Parent))
               << 16 |
           kernel.CurrentPsp();
}

uint32_t SetTaskSignalProc(Kernel &kernel, uint16_t handle, uint32_t function)
{
    return SetFunction(kernel, handle, tdb::SignalFunction, function);
}

uint32_t GlobalNotify(Kernel &kernel, uint32_t function)
{
    return SetFunction(kernel, 0, tdb::NotifyFunction, function);
}

void SignalHandlerDefault(Kernel &, uint16_t, uint16_t) {}

// The function for Ctrl-Break, and how it is to be used; 0 puts KERNEL's back.
uint16_t SetSigHandler(Kernel &kernel, uint32_t handler, uint32_t old_handler, uint32_t old_type, uint16_t type, uint16_t action)
{
    if (action != 1 || !kernel.current)
        return 1;
    uint8_t *const database = kernel.Database(*kernel.current);
    if (uint8_t *at = kernel.guest.At(old_handler, 4))
        Store32(at, Load32(database + tdb::SignalHandler));
    if (uint8_t *at = kernel.guest.At(old_type, 2))
        Store16(at, Load16(database + tdb::SignalType));
    Store32(database + tdb::SignalHandler, handler ? handler : kernel.DefaultSignalHandler());
    Store16(database + tdb::SignalType, type);
    return 0;
}

void ExitKernel(Kernel &kernel, uint16_t code) { kernel.ExitKernel(code); }

uint16_t GetNumTasks(Kernel &kernel) { return uint16_t(kernel.CountTasks()); }
uint16_t IsTask(Kernel &kernel, uint16_t handle) { return handle && kernel.FindTask(handle) ? handle : uint16_t(0); }

uint16_t SetErrorMode(Kernel &kernel, uint16_t mode) { return SetField(kernel, 0, tdb::ErrorMode, mode); }

// --- MakeProcInstance: a piece of code for each function and instance, which
// loads the instance's data segment into AX: MOV AX,data / JMP FAR function.
// They lie in the task database, and more of them in blocks behind it.

uint32_t MakeProcInstance(Kernel &kernel, uint32_t function, uint16_t)
{
    const uint16_t data = Caller(kernel).ds;
    const Module *module = kernel.ModuleOf(data);
    if ((module && module->library) || !kernel.current)
        return function; // a library's functions load it themselves
    uint16_t selector = Load16(kernel.Database(*kernel.current) + tdb::CodeAlias);
    unsigned block = tdb::Thunks;
    for (;;)
    {
        uint8_t *const segment = kernel.guest.At(FarPointer(selector, 0), block + ThunkBlockSize);
        if (!segment)
            return 0;
        if (const uint16_t place = Load16(segment + block + FirstFree))
        {
            Store16(segment + block + FirstFree, Load16(segment + place));
            const unsigned thunk = place - ThunkLink;
            segment[thunk] = 0xb8;
            Store16(segment + thunk + 1, data);
            segment[thunk + 3] = 0xea;
            Store32(segment + thunk + 4, function);
            return FarPointer(selector, thunk);
        }
        uint16_t next = Load16(segment + block + NextBlock);
        if (!next)
        {
            GlobalHeap::Block *more = kernel.heap.AllocateCode(ThunkBlockSize, 0, kernel.current->psp);
            if (!more)
                return 0;
            MakeThunkBlock(kernel.heap.Data(*more), 0);
            next = more->selector;
            Store16(kernel.guest.At(FarPointer(selector, block), 2), next);
        }
        selector = next;
        block = 0;
    }
}

uint16_t FreeProcInstance(Kernel &kernel, uint32_t thunk)
{
    const auto selector = uint16_t(thunk >> 16);
    uint8_t *const code = kernel.guest.At(thunk, ThunkSize);
    if (!code || !kernel.current || code[0] != 0xb8 || code[3] != 0xea)
        return 0;
    const bool in_database = selector == Load16(kernel.Database(*kernel.current) + tdb::CodeAlias);
    uint8_t *const free = kernel.guest.At(FarPointer(selector, (in_database ? unsigned(tdb::Thunks) : 0u) + FirstFree), 2);
    std::memset(code, 0, ThunkLink);
    Store16(code + ThunkLink, Load16(free));
    Store16(free, (thunk & 0xffff) + ThunkLink);
    return 1;
}

// --- Other stacks

constexpr unsigned CatchSize = 18;

// The buffer: IP, CS, SP, BP, SI, DI, DS, (unused), SS
uint16_t Catch(Kernel &kernel, uint32_t buffer)
{
    const Registers &r = Caller(kernel);
    uint8_t *const at = kernel.guest.At(buffer, CatchSize);
    if (!at)
        return 0;
    const uint32_t saved[] = {r.eip, r.cs, r.esp, r.ebp, r.esi, r.edi, r.ds, 0, r.ss};
    for (unsigned i = 0; i < std::size(saved); ++i)
        Store16(at + i * 2, uint16_t(saved[i]));
    return 0;
}

void Throw(Kernel &kernel, uint32_t buffer, uint16_t result)
{
    Registers &r = Caller(kernel);
    const uint8_t *at = kernel.guest.At(buffer, CatchSize);
    if (!at)
        return;
    r.eip = Load16(at);
    r.cs = Load16(at + 2);
    Registers::Low(r.esp, Load16(at + 4));
    Registers::Low(r.ebp, Load16(at + 6));
    Registers::Low(r.esi, Load16(at + 8));
    Registers::Low(r.edi, Load16(at + 10));
    r.ds = Load16(at + 12);
    r.ss = Load16(at + 16);
    Registers::Low(r.eax, result);
}

// The frame of the function that calls, from SP up to BP, goes along; the word
// below BP reads 0 on the new stack.
void SwitchStackTo(Kernel &kernel, uint16_t segment, uint16_t start, uint16_t top)
{
    Registers &r = Caller(kernel);
    const auto bp = uint16_t(r.ebp);
    const auto frame = uint16_t(bp - r.sp());
    uint8_t *const old_saved = kernel.guest.At(FarPointer(r.ss, uint16_t(r.sp() - 2)), 2u + frame);
    uint8_t *const new_frame = kernel.guest.At(FarPointer(segment, uint16_t(start - frame)), frame ? frame : 1);
    uint8_t *const header = kernel.guest.At(FarPointer(segment, 0), 16);
    if (!old_saved || !new_frame || !header)
        return;
    Store16(old_saved, bp);
    std::memmove(new_frame, old_saved + 2, frame);
    if (frame >= 2)
        Store16(new_frame + frame - 2, 0);
    Store16(header + SavedSp, r.sp() - 2u);
    Store16(header + SavedSs, r.ss);
    Store16(header + StackLimit, top);
    Store16(header + StackLowest, start);
    Store16(header + StackStart, start);
    r.ss = segment;
    Registers::Low(r.esp, uint16_t(start - frame));
    Registers::Low(r.ebp, start);
}

void SwitchStackBack(Kernel &kernel)
{
    Registers &r = Caller(kernel);
    uint8_t *const header = kernel.guest.At(FarPointer(r.ss, 0), 16);
    if (!header)
        return;
    const uint16_t sp = Load16(header + SavedSp), ss = Load16(header + SavedSs);
    const uint8_t *saved = kernel.guest.At(FarPointer(ss, sp), 2);
    if (!saved)
        return;
    Store32(header + SavedSp, 0);
    r.ss = ss;
    Registers::Low(r.ebp, Load16(saved));
    Registers::Low(r.esp, uint16_t(sp + 2));
}

} // namespace

void AddTaskFunctions(Exports &table)
{
    table.Add(0, "SignalHandlerDefault", SignalHandlerDefault);
    table.Add(2, "EXITKERNEL", ExitKernel);
    table.Add(29, "YIELD", Yield);
    table.Add(30, "WAITEVENT", WaitEvent);
    table.Add(31, "POSTEVENT", PostEvent);
    table.Add(32, "SETPRIORITY", SetPriority);
    table.Add(33, "LOCKCURRENTTASK", LockCurrentTask);
    table.Add(34, "SETTASKQUEUE", SetTaskQueue);
    table.Add(35, "GETTASKQUEUE", GetTaskQueue);
    table.Add(36, "GETCURRENTTASK", GetCurrentTask);
    table.Add(37, "GETCURRENTPDB", GetCurrentPdb);
    table.Add(38, "SETTASKSIGNALPROC", SetTaskSignalProc);
    table.Add(51, "MAKEPROCINSTANCE", MakeProcInstance);
    table.AddAlsoInCx(52, "FREEPROCINSTANCE", FreeProcInstance);
    table.Add(55, "CATCH", Catch);
    table.Add(56, "THROW", Throw);
    table.Add(91, "INITTASK", InitTask);
    table.Add(107, "SETERRORMODE", SetErrorMode);
    table.Add(108, "SWITCHSTACKTO", SwitchStackTo);
    table.Add(109, "SWITCHSTACKBACK", SwitchStackBack);
    table.Add(117, "OLDYIELD", OldYield);
    table.Add(118, "GETTASKQUEUEDS", GetTaskQueueDs);
    table.Add(119, "GETTASKQUEUEES", GetTaskQueueEs);
    table.Add(122, "ISTASKLOCKED", IsTaskLocked);
    table.Add(140, "SETSIGHANDLER", SetSigHandler);
    table.Add(150, "DIRECTEDYIELD", DirectedYield);
    table.Add(152, "GETNUMTASKS", GetNumTasks);
    table.Add(154, "GLOBALNOTIFY", GlobalNotify);
    table.Add(155, "GETTASKDS", GetTaskDs);
    table.Add(320, "ISTASK", IsTask);
}

} // namespace neo3x
