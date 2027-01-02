// SPDX-License-Identifier: GPL-2.0-or-later
// neo3x's KERNEL, which replaces KRNL386: modules, memory, tasks, resources,
// settings, and DOS for Windows programs. docs/KERNEL.md says what programs
// and the original USER and GDI expect of it.
//
// The functions programs call are in the files of this folder, collected in
// tables (exports.h). This class is what those files share.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <sys/user.h>
#include <utility>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "cpu/instruction.h"
#include "cpu/ldt.h"
#include "cpu/native_cpu.h"
#include "dos/disk.h"
#include "dos/dos.h"
#include "drivers/devices.h"
#include "drivers/drivers.h"
#include "kernel/call_log.h"
#include "kernel/exports.h"
#include "kernel/global_heap.h"
#include "kernel/module.h"
#include "kernel/task.h"

namespace neo3x
{

class Settings;
struct BuiltInModule;

std::string Hex(unsigned value); // "0588h"

class Kernel
{
  public:
    static constexpr uint16_t WindowsVersion = 0x030a;
    static constexpr const char *WindowsDirectory = "C:\\WINDOWS";
    static constexpr const char *SystemDirectory = "C:\\WINDOWS\\SYSTEM";
    // Smaller results of LoadLibrary, LoadModule and WinExec are errors.
    static constexpr uint16_t FirstHandle = 32;
    enum LoadError : uint16_t
    {
        DidNotStart = 0,
        IsProgram = 5,
        OutOfMemory = 8,
        WrongVersion = 11,
        SecondDataSegment = 16,
        NotWindows = 20,
    };

    // The folder that is drive C:
    explicit Kernel(const std::filesystem::path &drive_c, const Devices &devices = {});
    ~Kernel();

    // Starts Windows and this program as its shell (if it is empty, the one in
    // SYSTEM.INI), and runs until the last task has ended. False if that is not
    // possible.
    bool Run(const std::string &program, std::string &error);
    // Without GDI and USER, for programs that need neither
    bool kernel_only = false;
    // 386 Enhanced mode, as with WIN /3; otherwise Standard mode, as with WIN /S
    bool enhanced = true;
    uint16_t WinFlags() const; // of GetWinFlags
    // Writes each call of a function of KERNEL or a driver to stderr, and those
    // that programs and libraries make of each other's.
    bool trace = false;

    Guest guest;
    GlobalHeap heap{guest};
    Dos dos;
    std::unique_ptr<Drivers> drivers;

    // --- calls into the guest (kernel.cpp)

    // Calls a far function; `entry` holds the registers it starts with. A
    // fault in it ends the task.
    uint32_t CallGuest(uint32_t function, Registers entry, std::initializer_list<uint16_t> arguments);
    // KERNEL's own stack, for functions that must not run on the task's.
    void UseKernelStack(Registers &registers) const;
    // And for those that interrupt others, one for each level
    enum InterruptLevel : unsigned
    {
        TimerLevel,
        EventLevel,
        SoundLevel,
        InputLevel,
        NetworkLevel,
        FaultLevel,
        InterruptLevels
    };
    void UseInterruptStack(Registers &registers, InterruptLevel level) const;
    void UseFaultStack(Registers &registers) const;
    // The place in 16-bit code of the function that enlarges a full local heap.
    uint32_t DefaultLocalNotify() const { return default_local_notify; }
    // And of the one for Ctrl-Break.
    uint32_t DefaultSignalHandler() const { return default_signal_handler; }
    // A far pointer to a text in KERNEL's own segment, until the next one.
    uint32_t Scratch(std::string_view text);
    uint32_t ErrorModeByte() const;
    // INT 21h, for programs and for KERNEL's own functions (interrupts.cpp).
    // `tell`: the function of FileCDR hears of changed files.
    void DosCall(Registers &registers, bool tell = true);
    // Ends the task.
    [[noreturn]] void Exit(uint16_t exit_value);
    // Ends all of Windows. `code` is what KRNL386 tells WIN.COM.
    [[noreturn]] void ExitKernel(uint16_t code);
    uint16_t exit_code = 0;
    enum ExitCode : uint16_t
    {
        StartAgain = 0x42,
        StartPcAgain = 0x43,
        StartAgainAfterProgram = 0x44, // of DOS: ExitWindowsExec
    };
    // That program and its parameters
    std::string ProgramInBetween() const;
    // The same because it cannot go on: Run fails, with this reason.
    [[noreturn]] void StopWindows(const std::string &why);
    // Where a fault at this address goes on, from its module's `__GP`; or 0.
    uint16_t RecoveryOffset(uint16_t code_selector, uint16_t offset) const;
    uint16_t environment = 0; // the selector of the one all tasks share
    uint32_t file_change_function = 0;
    uint16_t file_change_task = 0; // who gave that function
    void TellFileChange(uint16_t dos_function, const std::string &path);

    // --- what programs that asked TOOLHELP for it are told (notices.cpp)

    enum class Notice : uint16_t
    {
        SegmentLoaded = 1,
        SegmentFreed = 2,
        LibraryStarts = 3,
        TaskStarts = 4,
        TaskEnds = 5,
        ModuleGoes = 6,
        TaskIn = 8, // it runs from now on
        TaskOut = 9,
        Text = 11, // OutputDebugString
        Error = 12,
        BadParameter = 13,
    };
    struct Listener
    {
        static constexpr uint16_t WantsSwitches = 1; // a flag
        uint16_t task = 0;
        uint32_t function = 0;
        uint16_t flags = 0;
    };
    // Each task has one at most.
    struct Listeners
    {
        bool Add(const Listener &one);
        bool Remove(uint16_t task);
        std::vector<Listener> all;
    };
    Listeners listeners;
    // Asks one after the other until one says that it is done.
    void Notify(Notice what, uint32_t data = 0);
    void NotifyLoaded(const Module &module, unsigned number);
    void NotifyLibraryStarts(const Module &library, uint32_t start);
    void NotifyModuleGoes(const Module &module);
    void NotifyError(uint16_t error, uint32_t information);
    void NotifyBadParameter(uint16_t error, uint32_t function, uint32_t value);

    // --- who gets the faults of all programs (catchers.cpp)

    Listeners catchers;
    // The one that was asked last does not want it: the next one, or KERNEL.
    void PassOn();
    // Ends a task as TerminateApp does; the running one at once.
    void EndOther(const Task &task);
    // A waiting task goes on here, with its stack as it is, and gets its turn now.
    bool GoOnAt(uint16_t handle, uint32_t place);

    // --- messages for the user, on stderr (messages.cpp)

    void Report(const std::string &text) const;
    std::string ProgramName() const; // of the running task
    // "TASKB.EXE, segment 1 at 0588h"
    std::string PlaceOf(uint16_t code_selector, uint16_t offset) const;
    // The functions that wait for the running one, a line for each
    std::string Callers() const;
    // The running program, and the place in guest.cpu.registers
    std::string CallerPlace() const;
    void ReportMissingFunction(const std::string &function, const std::string &outcome = "the program got an error back") const;
    // Where another module called into this one, and which function
    struct OutsideCall
    {
        uint32_t from = 0, function = 0;
    };
    OutsideCall CallInto(const Module &module, uint16_t stack_offset) const;
    // USER or GDI refused an argument: BX and CX:AX of K327.
    void ReportBadArgument(uint16_t error, uint32_t value);
    // Something wrote over the "local heap" or "atom table" of a segment; told once for each.
    void ReportDamage(uint16_t data_segment, const std::string &what, unsigned place);
    std::set<std::pair<uint16_t, std::string>> damaged; // those that were told
    // This happened; and which calls of KERNEL and the drivers came before it
    void ReportWithCalls(const std::string &text) const;
    // For `trace`: the arguments of a call; and what it returned
    void TraceCall(const CallLog::Record &call) const;
    void TraceForeignCall(const std::string &function) const;
    void TraceDos(const Registers &registers, bool before) const;
    void TraceResult(const std::string &module, const Export &function) const;
    void ReportNotLoaded(const std::string &name) const;
    // Why the last Load, Start or LoadSegment failed: "it needs ...", "there is no ..."
    std::string load_failure;

    // --- what KERNEL calls in USER (windows.cpp). Each does nothing while USER
    // has not started.

    // The percentage of USER's and GDI's memory that is free: of the fuller one,
    // or of one of them
    enum ResourceHeap : uint16_t
    {
        OfBoth,
        OfGdi,
        OfUser,
    };
    unsigned FreeResources(ResourceHeap heap_of = OfBoth);
    // A library was loaded (before its start function runs), or goes.
    enum LibrarySignal : uint16_t
    {
        LibraryLoaded = 0x40,
        LibraryUnloaded = 0x80,
    };
    void TellUser(const Module &library, LibrarySignal signal);
    // The place of the first one in USER's list of window classes, or 0
    uint16_t FirstWindowClass();
    // USER's box for errors. True if the user chose the second button.
    // `entry` as for CallGuest.
    enum class Buttons
    {
        Close,
        CloseOrIgnore,
        CancelOrRetry,
    };
    bool ShowErrorBox(const Registers &entry, const std::string &text, const std::string &title, Buttons buttons = Buttons::Close);
    static constexpr const char *ErrorTitle = "Application Error";
    // USER shows no box for a program that has no queue for messages yet. So that
    // it does not just vanish, the program that started it shows the box.
    void ShowErrorOf(uint16_t ended_task);
    // The same for a library that is not there, unless the program turned it off
    void ShowMissingFile(const std::string &name);
    // A program wants something from a disk that is not there, or to write to one that is
    // protected. True if the user has changed that, and it is to try again.
    bool AskForDisk(unsigned drive, DosError error);
    bool ErrorModeHas(uint16_t flag) const; // of SetErrorMode
    // Calls a function of USER. `otherwise`: the result when there is none
    uint16_t CallUser(unsigned ordinal, std::initializer_list<uint16_t> arguments, uint16_t otherwise = 0);
    // Lets other tasks run, as the function Yield does: a task that has a
    // queue for messages does it through USER.
    void YieldTask();

    // --- modules (loader.cpp)

    std::vector<std::unique_ptr<Module>> modules; // in the order they were loaded; KERNEL first
    uint8_t *Table(const Module &module) const { return guest.memory.At(heap.Find(module.handle)->address); }
    uint8_t *SegmentEntry(const Module &module, unsigned number) const;
    unsigned SegmentNumber(const Module &module, uint16_t selector) const; // 0: none of its
    Module *FindModule(std::string_view name) const;
    Module *FindFile(std::string_view name) const;
    // Of its handle, an instance, or any segment of it
    Module *ModuleOf(uint16_t handle) const;
    // The same for functions that take any handle in place of a module's: memory
    // that a program allocated stands for the program.
    Module *ModuleBehind(uint16_t handle) const;
    // Of a program the latest; of a library without data the module's handle
    uint16_t InstanceOf(const Module &module) const;
    // A far pointer (FFFFh:value for a constant), or 0.
    uint32_t EntryPoint(const Module &module, unsigned ordinal) const;
    uint32_t EntryPoint(const Module &module, std::string_view name) const;
    unsigned OrdinalOf(const Module &module, std::string_view name) const;
    std::string NameOf(const Module &module, unsigned ordinal) const; // "" if it has none
    // "USER.REGISTERCLASS": the last exported function that begins before this address
    std::string FunctionAt(uint16_t code_selector, uint16_t offset) const;
    // Loads a program or library with everything it imports, or finds it, and
    // counts one more use of each. Returns 0 or an error. The libraries that are
    // added to `to_start` have to be started, in this order.
    uint16_t Load(const std::string &name, bool only_library, Module *&module, std::vector<Module *> &to_start);
    // Runs the start functions, on the stack in guest.cpu.registers.
    bool Start(const std::vector<Module *> &to_start);
    // One use less; unloads what nobody uses any more.
    void Release(Module &module);
    bool LoadSegment(Module &module, unsigned number);
    // Memory of this size (0: only a handle) for a segment with these flags
    GlobalHeap::Block *AllocateSegment(uint32_t size, unsigned flags, uint16_t owner);
    // What LoadSegment does to exported functions, once more: PatchCodeHandle
    void PatchCode(uint16_t handle);
    // The code touched a segment that is not in memory: loads it, or returns false.
    bool SegmentMissing(uint16_t selector);
    uint16_t NewInstance(Module &module);
    // A mistake in that function ends only the function, as on the original.
    void CallExitFunction(Module &module, uint16_t reason);
    struct ExitFunctionFailed // thrown for that
    {
    };
    bool InExitFunction() const { return exit_function.module && exit_function.task == current; }
    std::string SearchFile(std::string_view name, DosError &error) const;
    // Whether neo3x has its own in place of this file, which may be on no disk
    bool IsReplaced(const std::string &path) const { return replaced_files.contains(path); }
    std::vector<std::string> SearchFolders() const; // where a name without a folder is looked for

    // --- tasks (task.cpp)

    std::vector<Task *> tasks; // in the order in which they are asked
    Task *current = nullptr;
    uint8_t *Database(const Task &task) const { return guest.At(FarPointer(task.handle, 0), tdb::Size); }
    uint8_t *Prefix(const Task &task) const { return guest.At(FarPointer(task.psp, 0), psp::Size); }
    Task *FindTask(uint16_t handle) const; // 0 is the current one
    unsigned CountTasks() const; // without those that are ending
    Task *TaskOfPsp(uint16_t handle) const;
    uint16_t CurrentPsp() const { return current ? current->psp : kernel_psp; } // the owner of new memory
    Task *AddTask(Module &module, uint16_t instance, const CommandLine &tail, uint16_t show, uint16_t own_environment);
    void InitTask(Registers &registers);
    // Lets other tasks run; with `wait`, until this one has an event.
    void Yield(bool wait);
    // The same, and this task is the next one, if it has an event.
    void YieldTo(uint16_t handle);
    // The running task asks again and again for something that is no event: lets others
    // run, or waits for what is due next if none wants to.
    void Rest();
    void Signal(const Task &task, uint16_t code, uint16_t exit_value);
    void ExitWindowsAfterLastTask();
    void SetPriority(Task &task, int priority);
    uint16_t locked_task = 0; // no other one gets a turn
    void LockTask(uint16_t handle);

    // --- memory (memory.cpp)

    // For the functions with which programs free memory. The table of a module or a task
    // stays, because Windows cannot do without it; the user is told.
    bool FreeForProgram(GlobalHeap::Block &block);
    // GlobalLock: a far pointer, or 0.
    uint32_t LockMemory(uint16_t handle);

    // --- selectors (selector.cpp)

    uint16_t NewSelector(const Segment &segment);

    // --- resources (resource.cpp)

    void LoadPreloadedResources(Module &module);
    // Of the resource in this block, as a number; 0 if it is none, or has a name
    uint16_t ResourceType(uint16_t handle) const;
    uint32_t default_resource_handler = 0;

    // --- interrupts (interrupts.cpp)

    void SetUpVectors(const Task &task) const;
    bool Interrupt(unsigned number);
    // As the processor does it: the flags and the address go on the stack.
    void EnterHandler(uint32_t handler);
    uint32_t Vector(unsigned number) const;
    bool HasHandler(unsigned number) const { return Vector(number) != default_vectors[number]; }
    void SetVector(unsigned number, uint32_t handler);
    // INT 3 in KERNEL, on behalf of the function's caller
    void DebugBreak();
    // KERNEL's own answer to an interrupt nobody took over
    void DefaultInterrupt(unsigned number, Registers &registers);
    // INT 2Fh, for what depends on the mode (virtual_devices.cpp)
    void ModeCall(Registers &registers);
    // INT 31h (dpmi.cpp)
    void DpmiCall(Registers &registers);
    // A function that was called for a fault comes back.
    void ReturnFromFault();

    // --- settings (profile.cpp)

    std::unique_ptr<Settings> settings;
    // From SYSTEM.INI; `usual` if it is not there
    std::string SystemSetting(const std::string &section, const std::string &key, const std::string &usual);

    // --- modules of neo3x's own (kernel.cpp)

    // Makes a module of C++ functions, in place of a file. With `resources` it
    // has those of the file. False if there is no memory.
    bool AddBuiltIn(const std::string &name, const std::string &path, bool resources, void (*add)(Exports &));
    // The same for a module that Windows loads later: it gets this one then. The
    // path of the file, or only its name, for wherever a program has it
    void ReplaceFile(const std::string &name, const std::string &path, void (*add)(Exports &));

  private:
    bool SetUp(std::string &error);
    bool AddKernelModule(std::string &error);
    void KeepDeviceFunctions(const std::map<std::string, uint16_t> &places, uint16_t code_selector);
    std::map<uint16_t, uint32_t> device_functions; // of the virtual device drivers, by their numbers
    // Puts a structure for a program where notices have their place. It begins
    // with its size, which is not in `words`.
    uint32_t NoticeStructure(std::initializer_list<uint16_t> words, std::string_view name = {});
    uint16_t AddStub(BuiltInModule &built, const Function &function);
    void AddStubs(BuiltInModule &built, const Exports &functions);
    Module *LoadBuiltIn(const BuiltInModule &built, const std::string &path);
    BuiltInModule MakeBuiltIn(const std::string &name, void (*add)(Exports &));
    // From the disk, or neo3x's own in its place
    std::vector<uint8_t> ModuleFile(const std::string &path) const;
    std::map<std::string, std::vector<uint8_t>> replaced_files; // by path or name
    struct ExitFunction
    {
        const Module *module = nullptr; // whose function is at work, in this task
        const Task *task = nullptr;
    } exit_function;
    bool StartWindows(std::string &error);
    bool BecomeTask();
    Task *StartShell(const std::string &program, std::string &error);
    uint32_t UserFunction(unsigned ordinal) const;
    void TellUserOfFirstTask();
    void TellUserIdle();
    void ExitThroughUser();
    uint16_t AddEnvironment(const std::vector<std::string> &variables, const std::string &program);
    // "PATH=C:\\WINDOWS" and so on, with what C:\\AUTOEXEC.BAT sets (environment.cpp)
    std::vector<std::string> DosVariables();
    std::vector<std::string> path_folders; // of PATH
    bool Fault(const Event &event);
    bool FaultUncaught(const Event &event); // that nobody of `catchers` wanted
    void InterruptUncaught(unsigned number);
    // Calls the function of the first one from this number on; false if none is left.
    bool GiveToCatcher(unsigned number, uint16_t error, unsigned first);
    bool DefaultFault(const Event &event);
    void EnterFaultHandler(const Event &event, uint32_t handler);
    uint16_t LeaveFaultHandler(uint16_t frame);
    bool LoadBiosSelector(const Event &event);
    bool ServePort(const Event &event);
    uint8_t ReadClockChip();
    uint8_t clock_register = 0;
    bool ServeCoprocessor(const Event &event);
    void FindCalculation();
    // The segments of the coprocessor's instruction whose error is being served, and of its operand
    struct Calculation
    {
        uint16_t code = 0, operand = 0;
    } failed_calculation;
    void ServeDos(Registers &registers, bool tell);
    bool ServeDpmi(Registers &registers);
    bool RealModeInterrupt(unsigned number, uint8_t *block);
    void MirrorPlace() const;

    // Reports it, and shows USER's boxes for it. True: the program goes on
    // behind the instruction.
    bool ShowFault(const Event &event);
    std::array<uint8_t, LongestInstruction> CodeAt(uint16_t selector, uint16_t offset) const; // 0 outside the segment
    std::string EveryTaskWaits() const;
    std::string TextOf(const CallLog::Record &call) const;
    std::string WhyNotFound(std::string_view name, DosError error) const;
    std::string WhyLibraryMissing(const std::string &file) const;
    using MissingLibraries = std::vector<std::pair<std::string, std::string>>; // its file, and the one that needs it
    std::string ListMissing(const MissingLibraries &libraries) const;
    std::string SearchedFolders() const;
    // Keep the reason; return the error, or false.
    uint16_t LoadFails(uint16_t error, std::string why);
    bool SegmentFails(unsigned number, const std::string &why);

    // Of programs that load themselves (own_loader.cpp)
    uint8_t *LoaderTable(const Module &module);
    bool FillLoaderTable(const Module &module);
    uint32_t CallOwnLoader(const Module &module, unsigned function, std::initializer_list<uint16_t> arguments);
    bool WithFileOf(const Module &module, const std::function<void(uint16_t file)> &use);
    uint16_t StartOwnLoader(Module &module); // which loads what is needed at the start; 0 or an error
    bool LoadWithOwnLoader(const Module &module, unsigned number);
    struct
    {
        uint32_t alloc = 0, entry_address = 0;
    } own_loader_functions; // of KERNEL, for them
    Module *AddModule(const std::string &path, std::vector<uint8_t> file, uint16_t &error);
    uint16_t AddWithImports(const std::string &path, Module *&module, std::vector<Module *> &added, MissingLibraries &missing);
    void RemoveAfter(std::vector<Module *> &added, size_t count);
    void Remove(Module &module);
    void CallSafely(const std::function<void()> &step) const;
    void AllocateSegments(Module &module, uint16_t &error);
    // For `trace`: what a module calls in place of a function of another one.
    uint32_t TracedFunction(const Module &module, unsigned ordinal, uint32_t function);
    bool Relocate(Module &module, unsigned number, uint8_t *data, uint32_t size);
    void PatchPrologues(const Module &module, unsigned number, uint8_t *data, uint32_t size);
    std::vector<Module *> Closure(Module &module) const;

    static void TaskMain(unsigned high, unsigned low);
    void RunTask();
    void EndTask(Task &task, uint16_t exit_value);
    void Insert(Task &task, bool in_front);
    void Remove(Task &task);
    void LinkTasks();
    Task *NextTask();
    Task *AwaitTask();
    void SwitchTo(Task &task);
    [[noreturn]] void ExitWindows();
    void FreeEndedTasks();

    std::list<Exports> exports; // KERNEL's, and those of the drivers
    CallLog calls;
    struct
    {
        uint16_t task = 0;
        std::string program, text;
    } unshown_error; // the last box that USER did not show
    std::set<std::pair<uint32_t, uint16_t>> reported_arguments; // by place and error, so that each is told once
    std::map<uint32_t, uint32_t> traced_functions;               // the stub for each
    uint32_t traced_code = 0;                                    // where the next stub goes
    const Module *user = nullptr; // when it has started
    bool user_is_ready = false;   // it knows that the first task runs
    uint16_t kernel_psp = 0;
    uint16_t data_selector = 0; // KERNEL's own data segment
    uint16_t bios_selector = 0; // of the BIOS data at 0040:0000
    uint32_t default_local_notify = 0, default_signal_handler = 0;
    uint32_t catcher_return = 0, end_itself = 0; // where those of `catchers` return to; and what ends a task
    uint16_t caught_error = 0;                   // the code of the fault that they have now
    uint32_t break_return = 0; // where INT 3 of DebugBreak goes on: it returns to the caller
    std::array<uint32_t, 256> vectors = {};
    std::array<uint32_t, 256> default_vectors = {};
    // Functions for the processor's faults (INT 31h 0203h), and KERNEL's own
    std::array<uint32_t, 32> fault_handlers = {};
    std::array<uint32_t, 32> default_fault_handlers = {};
    uint32_t fault_return = 0;
    // What programs set for real mode, which there is none of (INT 31h 0201h),
    // and their selectors for its segments (0002h)
    std::array<uint32_t, 256> real_mode_vectors = {};
    std::map<uint16_t, uint16_t> real_mode_segments;
    ucontext_t main_context = {};
    user_fpregs_struct first_fpu = {};
    std::unique_ptr<Task> first_task; // KERNEL itself, until the shell runs
    std::vector<Task *> ended;
    std::string failure;
};

} // namespace neo3x
