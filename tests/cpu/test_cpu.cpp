// SPDX-License-Identifier: GPL-2.0-or-later
// Tests of the native CPU core: 16-bit programs (the .asm files here) run
// natively, and this program looks at what they did.
//
//   test_cpu FIXTURES          runs every test, each in its own process
//   test_cpu FIXTURES NAME     runs one, in this process (for a debugger)
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <ios>
#include <iterator>
#include <random>
#include <ratio>
#include <signal.h>
#include <stdlib.h>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>
#include "check.h"
#include "cpu/guest.h"
#include "cpu/instruction.h"
#include "cpu/ldt.h"
#include "cpu/native_cpu.h"

using namespace neo3x;

namespace
{

std::string fixtures;

constexpr unsigned FirstSlot = 32; // fixture.inc
constexpr uint32_t LoadAddress = 0x100000, StackAddress = 0x80000, StackSize = 0x2000;
constexpr unsigned FlagCode = 1, FlagAbsent = 2;
constexpr unsigned ExitInterrupt = 0x20;

// A fixture in memory, ready to run its first segment.
struct Program
{
    Guest guest;
    std::vector<Segment> segments;

    explicit Program(const char *name)
    {
        std::string error;
        CHECK_MESSAGE(guest.Create(error), error);
        std::ifstream file(fixtures + "/" + name + ".bin", std::ios::binary);
        const std::vector<char> image((std::istreambuf_iterator<char>(file)), {});
        CHECK_MESSAGE(!image.empty(), std::string("no fixture ") + name);
        std::memcpy(guest.memory.At(LoadAddress), image.data(), image.size());
        const auto word = [&](unsigned index) { return ReadWord(LoadAddress + index * 2); };
        const unsigned count = word(0);
        for (unsigned i = 0; i < count; ++i)
        {
            Segment segment;
            segment.base = LoadAddress + word(1 + i * 3);
            segment.limit = word(2 + i * 3) - 1u;
            segment.code = word(3 + i * 3) & FlagCode;
            segment.present = !(word(3 + i * 3) & FlagAbsent);
            segments.push_back(segment);
            Set(i, segment);
        }
        Segment stack;
        stack.base = StackAddress;
        stack.limit = StackSize - 1;
        const unsigned slot = guest.ldt.Allocate();
        CHECK_MESSAGE(guest.ldt.Set(slot, stack, error), error);
        Registers &r = guest.cpu.registers;
        r.ss = Ldt::Selector(slot);
        r.esp = StackSize;
        r.cs = Selector(0);
    }

    static uint16_t Selector(unsigned segment) { return Ldt::Selector(FirstSlot + segment); }
    void Set(unsigned index, const Segment &segment)
    {
        std::string error;
        CHECK_MESSAGE(guest.ldt.Set(FirstSlot + index, segment, error), error);
    }
    void SetPresent(unsigned index, bool present)
    {
        segments[index].present = present;
        Set(index, segments[index]);
    }
    uint16_t ReadWord(uint32_t linear) const
    {
        uint16_t value;
        std::memcpy(&value, guest.memory.At(linear), 2);
        return value;
    }
    uint16_t Data(unsigned segment, unsigned offset) const { return ReadWord(segments[segment].base + offset); }

    // Runs until the fixture ends itself.
    void Finish()
    {
        const Event event = guest.Run();
        CHECK_MESSAGE(event.kind == Event::Interrupt && event.number == ExitInterrupt, guest.Describe(event));
    }
};

Program *current = nullptr;

void Sum(Call &call)
{
    // Uses the host's floating point and thread-local storage on the way.
    static thread_local volatile double calls = 0;
    calls = calls + 0.5;
    call.ReturnLong(call.Word(6) + call.Long(2) + call.Word(0));
}

void Callback(Call &call)
{
    const uint32_t function = call.Long(2);
    Registers entry = call.guest.cpu.registers;
    entry.cs = uint16_t(function >> 16);
    entry.eip = uint16_t(function);
    uint32_t result = 0;
    Event failure;
    CHECK_MESSAGE(call.guest.CallFar(entry, {call.Word(0)}, result, failure), call.guest.Describe(failure));
    EQUAL(call.guest.cpu.registers.esi, 0x11112222u);
    call.Return(uint16_t(result));
}

int nothing_calls = 0;
void Nothing(Call &) { ++nothing_calls; }

void AddFunctions(Program &program)
{
    EQUAL(program.guest.AddFunction({"Sum", 8, Sum}), 1);
    EQUAL(program.guest.AddFunction({"Callback", 6, Callback}), 2);
    EQUAL(program.guest.AddFunction({"Nothing", 0, Nothing}), 3);
}

// calls.asm

void Calls()
{
    Program program("calls");
    AddFunctions(program);
    program.Finish();
    const auto data = [&](unsigned word) { return program.Data(2, word * 2); };
    EQUAL(data(0), 1234); // the far call
    EQUAL(data(1), 12);   // Sum, low and high word
    EQUAL(data(2), 2);
    EQUAL(data(3), 42);   // the callback
    EQUAL(data(4), 0);    // the high word of ESP
    EQUAL(data(5), 1);    // it got to the end
    EQUAL(nothing_calls, 1);
}

void UnknownStub()
{
    Program program("calls"); // without its functions
    const Event event = program.guest.Run();
    CHECK(event.kind == Event::Interrupt);
    EQUAL(event.number, Guest::StubInterrupt);
}

// absent.asm

void NotPresentSegments()
{
    Program program("absent");
    current = &program;
    AddFunctions(program);
    program.guest.on_not_present = [](Guest &, uint16_t selector) {
        const unsigned index = Ldt::Slot(selector) - FirstSlot;
        CHECK(index == 1 || index == 3);
        CHECK(!current->segments[index].present);
        current->SetPresent(index, true);
        return true;
    };
    // Nothing() discards both segments, like KERNEL when it needs memory.
    struct Discard
    {
        static void Serve(Call &)
        {
            current->SetPresent(1, false);
            current->SetPresent(3, false);
        }
    };
    Program &p = program;
    const uint16_t discard = p.guest.AddFunction({"Discard", 0, Discard::Serve});
    Guest::WriteStub(p.guest.memory.At(p.segments[4].base), discard);
    program.Finish();
    const auto data = [&](unsigned word) { return program.Data(2, word * 2); };
    EQUAL(data(0), 0x7777);
    EQUAL(data(1), 0x4242);
    EQUAL(data(2), 0x4343);
    EQUAL(data(3), 0x7777);
    EQUAL(data(4), 0x7777);
    EQUAL(data(5), 0x7777);
    EQUAL(data(6), 1);
}

// The stack segment has a fault of its own.
void NotPresentStack()
{
    Program program("absent");
    const unsigned slot = program.guest.ldt.Allocate();
    const uint16_t selector = Ldt::Selector(slot);
    Segment segment;
    segment.limit = 0xff;
    segment.present = false;
    std::string error;
    CHECK(program.guest.ldt.Set(slot, segment, error));
    const uint8_t code[] = {0x8e, 0xd0, 0xcd, ExitInterrupt}; // mov ss, ax; int 20h
    std::memcpy(program.guest.memory.At(program.segments[0].base), code, sizeof code);
    Registers::Low(program.guest.cpu.registers.eax, selector);
    const Event event = program.guest.Run();
    CHECK_MESSAGE(event.kind == Event::NotPresent, program.guest.Describe(event));
    EQUAL(event.selector, selector);
    EQUAL(event.number, 12u);
    EQUAL(program.guest.cpu.registers.ip(), 0);
    segment.present = true;
    CHECK(program.guest.ldt.Set(slot, segment, error));
    program.Finish();
    EQUAL(program.guest.cpu.registers.ss, selector);
}

void NotPresentUnserved()
{
    Program program("absent");
    const Event event = program.guest.Run();
    CHECK(event.kind == Event::NotPresent);
    EQUAL(event.selector, Program::Selector(3));
}

// events.asm

enum Case // the order of its table
{
    PastLimit, WriteCode, BadSelector, Divide, Invalid, StackLimit, Interrupts, LinuxCall, Flags, Alignment, Port,
    Spin, Floating, Steps, BiosData,
    AtPastLimit, AtBadSelector, AtDivide, AtStackLimit, AtBiosData, // where the fault must be reported
    CaseCount
};
enum Variable // offsets after the table
{
    IntCarry = CaseCount * 2,
    AlignedResult = IntCarry + 2,
    Release = AlignedResult + 2,
    SpinCx = Release + 2,
    SpinEdx = SpinCx + 2,
    PiRounded = SpinEdx + 4,
    StepCount = PiRounded + 2,
    StepsDone = StepCount + 4,
};

struct Events : Program
{
    explicit Events(Case which) : Program("events")
    {
        guest.cpu.registers.ds = Selector(1);
        guest.cpu.registers.eip = Data(1, which * 2);
    }
    uint32_t Long(unsigned offset) const { return Data(1, offset) | uint32_t(Data(1, offset + 2)) << 16; }
    void Fault(unsigned vector, uint32_t error, int at = -1)
    {
        const Event event = guest.Run();
        CHECK_MESSAGE(event.kind == Event::Exception, guest.Describe(event));
        EQUAL(event.number, vector);
        EQUAL(event.error, error);
        if (at >= 0)
            EQUAL(guest.cpu.registers.ip(), Data(1, unsigned(at) * 2));
        EQUAL(guest.cpu.registers.cs, Selector(0));
    }
};

void GeneralProtection()
{
    Events program(PastLimit);
    program.Fault(13, 0, AtPastLimit);
    EQUAL(uint16_t(program.guest.cpu.registers.esi), 0x1234);
    const std::string text = program.guest.Describe({Event::Exception, 13, 0, 0, 0});
    CHECK_MESSAGE(text.find("exception 13, error code 0000 at 0107:") == 0, text);
    CHECK_MESSAGE(text.find("SI=1234") != std::string::npos, text);
}
void WriteToCode() { Events(WriteCode).Fault(13, 0, WriteCode); }
void BadSelectorValue() { Events(BadSelector).Fault(13, 0x0ffc, AtBadSelector); }
// Linux's own descriptor table has something else at 0040h.
void BiosDataSelector() { Events(BiosData).Fault(13, 0x40, AtBiosData); }
void DivideByZero() { Events(Divide).Fault(0, 0, AtDivide); }
void InvalidInstruction() { Events(Invalid).Fault(6, 0, Invalid); }
void StackSegmentLimit() { Events(StackLimit).Fault(12, 0, AtStackLimit); }
void PortAccess() { Events(Port).Fault(13, 0, Port); }

void SoftwareInterrupts()
{
    static std::vector<unsigned> seen;
    Events program(Interrupts);
    program.guest.on_interrupt = [](Guest &guest, unsigned number) {
        if (number == ExitInterrupt)
            return false;
        seen.push_back(number);
        if (number == 0x21)
        {
            EQUAL(guest.cpu.registers.ax(), 0x3000);
            Registers::Low(guest.cpu.registers.eax, 0x0a03);
            guest.cpu.registers.eflags |= Registers::Carry;
        }
        return true;
    };
    program.Finish();
    CHECK((seen == std::vector<unsigned>{0x21, 3, 4, 0x80}));
    EQUAL(program.Data(1, IntCarry), 0x0a03);
}

// Were INT 80h to reach Linux, this process would end with exit code 7.
void NoLinuxCalls()
{
    Events program(LinuxCall);
    const Event event = program.guest.Run();
    CHECK(event.kind == Event::Interrupt);
    EQUAL(event.number, 0x80u);
}

void InterruptFlag()
{
    static std::vector<bool> seen;
    Events program(Flags);
    program.guest.on_interrupt = [](Guest &guest, unsigned number) {
        seen.push_back(guest.cpu.interrupts_enabled);
        return number != ExitInterrupt;
    };
    CHECK(program.guest.cpu.interrupts_enabled);
    program.Finish();
    CHECK((seen == std::vector<bool>{false, true, true}));
}

// A break waits while interrupts are off, and comes with STI.
void BreakAfterSti()
{
    static std::vector<unsigned> seen;
    Events program(Flags);
    program.guest.on_interrupt = [](Guest &guest, unsigned number) {
        seen.push_back(number);
        if (number == 0x60) // between CLI and STI
        {
            guest.cpu.Break();
            guest.cpu.BreakIn(std::chrono::nanoseconds(1)); // both are one
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return number != ExitInterrupt;
    };
    program.guest.on_break = [](Guest &guest) {
        CHECK(guest.cpu.interrupts_enabled);
        seen.push_back(0);
        return true;
    };
    program.Finish();
    CHECK((seen == std::vector<unsigned>{0x60, 0, 0x61, ExitInterrupt}));
}

// The time given last counts, and it is one break.
void BreakAfterATime()
{
    using namespace std::chrono;
    static int breaks = 0;
    static steady_clock::time_point began;
    Events program(Spin);
    current = &program;
    program.guest.on_break = [](Guest &guest) {
        const auto waited = steady_clock::now() - began;
        if (++breaks == 1)
        {
            CHECK(waited >= milliseconds(20));
            guest.cpu.BreakIn(milliseconds(20));
        }
        else
        {
            CHECK(waited >= milliseconds(40));
            *guest.memory.At(current->segments[1].base + Release) = 1;
        }
        return true;
    };
    began = steady_clock::now();
    program.guest.cpu.BreakIn(seconds(10));
    program.guest.cpu.BreakIn(milliseconds(20));
    program.Finish();
    EQUAL(breaks, 2);
    CHECK(steady_clock::now() - began < seconds(10));
}

void AlignmentFlag()
{
    Events program(Alignment);
    program.Finish();
    EQUAL(program.Data(1, AlignedResult), 0x5678);
}

void FloatingPoint()
{
    static volatile double host = 1;
    Events program(Floating);
    program.guest.on_interrupt = [](Guest &, unsigned number) {
        for (int i = 0; i < 100; ++i)
            host = host * 1.25 + 1;
        long double x87 = host;
        asm volatile("fldl2e; faddp" : "+t"(x87));
        return number != ExitInterrupt;
    };
    program.Finish();
    EQUAL(program.Data(1, PiRounded), 3);
}

// The guest loops without calling anything; the host gets it back.
void BreakIn()
{
    static int breaks = 0;
    static auto began = std::chrono::steady_clock::now();
    Events program(Spin);
    current = &program;
    program.guest.on_break = [](Guest &guest) {
        ++breaks;
        const Registers &r = guest.cpu.registers;
        EQUAL(r.cs, Program::Selector(0));
        EQUAL(r.cx(), 0xbeef);
        EQUAL(r.edx, 0x12345678u);
        if (breaks == 3)
            *guest.memory.At(current->segments[1].base + Release) = 1;
        return true;
    };
    std::atomic<bool> stop{false};
    std::thread clock([&] {
        while (!stop)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            program.guest.cpu.Break();
        }
    });
    program.Finish();
    stop = true;
    clock.join();
    CHECK(breaks >= 3);
    CHECK(std::chrono::steady_clock::now() - began < std::chrono::seconds(2));
    EQUAL(program.Data(1, SpinCx), 0xbeef);
    EQUAL(program.Long(SpinEdx), 0x12345678u);
}

void BreakBeforeRun()
{
    Events program(Spin);
    program.guest.cpu.Break(); // the thread's own signal: arrives at once
    CHECK(program.guest.Run().kind == Event::Break);
}

// Breaks at every point of the way in and out: none may be lost for good,
// change a register or crash.
void BreakRaces()
{
    static unsigned long breaks = 0, steps = 0;
    constexpr uint32_t Count = 300000;
    Events program(Steps);
    std::memcpy(program.guest.memory.At(program.segments[1].base + StepCount), &Count, 4);
    program.guest.on_break = [](Guest &) { return ++breaks, true; };
    program.guest.on_interrupt = [](Guest &guest, unsigned number) {
        if (number == ExitInterrupt)
            return false;
        EQUAL(guest.cpu.registers.ecx, steps);
        return ++steps, true;
    };
    std::atomic<bool> stop{false};
    // At random distances of up to 40 microseconds, so that they hit every
    // point. Without a pause the guest would get no turn at all.
    std::thread clock([&] {
        std::minstd_rand random(1);
        while (!stop)
        {
            const auto until = std::chrono::steady_clock::now() + std::chrono::nanoseconds(random() % 40000);
            while (std::chrono::steady_clock::now() < until)
                ;
            program.guest.cpu.Break();
        }
    });
    const auto began = std::chrono::steady_clock::now();
    program.Finish();
    const std::chrono::duration<double> time = std::chrono::steady_clock::now() - began;
    stop = true;
    clock.join();
    EQUAL(program.Long(StepsDone), Count);
    CHECK(breaks > 1000);
    std::printf("    %u interrupts and %lu breaks in %.2f s\n", Count, breaks, time.count());
}

void Speed()
{
    constexpr uint32_t Count = 200000;
    Events program(Steps);
    std::memcpy(program.guest.memory.At(program.segments[1].base + StepCount), &Count, 4);
    program.guest.on_interrupt = [](Guest &, unsigned number) { return number != ExitInterrupt; };
    const auto began = std::chrono::steady_clock::now();
    program.Finish();
    const std::chrono::duration<double, std::micro> time = std::chrono::steady_clock::now() - began;
    std::printf("    %.2f microseconds for a call out of the guest and back\n", time.count() / Count);
    CHECK(time.count() / Count < 100); // something is badly wrong above this
}

// The descriptor table

void Descriptors()
{
    Ldt ldt;
    std::string error;
    const unsigned one = ldt.Allocate(), three = ldt.Allocate(3), next = ldt.Allocate();
    EQUAL(one, Ldt::FirstSlot);
    EQUAL(three, one + 1);
    EQUAL(next, one + 4);
    ldt.Clear(one);
    EQUAL(ldt.Allocate(2), next + 1); // does not fit into the gap
    EQUAL(ldt.Allocate(), one);       // does
    EQUAL(ldt.Allocate(Ldt::Slots), 0u);

    Segment segment;
    segment.base = 0x1000;
    segment.limit = 0xff;
    CHECK(ldt.Set(one, segment, error));
    const uint16_t selector = Ldt::Selector(one);
    CHECK(ldt.Pointer(selector, 0xfe, 2) == reinterpret_cast<uint8_t *>(GuestMemory::HostBase + 0x10fe));
    CHECK(!ldt.Pointer(selector, 0xff, 2));
    CHECK(!ldt.Pointer(selector, 0xffffffff, 2));
    CHECK(!ldt.Pointer(uint16_t(selector & ~4), 0, 1)); // a selector of the GDT
    segment.expand_down = true;
    CHECK(ldt.Set(one, segment, error));
    CHECK(!ldt.Pointer(selector, 0xff, 1));
    CHECK(ldt.Pointer(selector, 0x100, 2));
    CHECK(!ldt.Pointer(selector, 0xffff, 2));
    segment.big = true; // would reach up to 4 GB
    CHECK(!ldt.Set(one, segment, error));
}

// No segment may reach the host's memory.
void SegmentsStayInside()
{
    Ldt ldt;
    std::string error;
    const unsigned slot = ldt.Allocate();
    Segment segment;
    segment.base = GuestMemory::Size - 0x100;
    segment.limit = 0xff;
    CHECK(ldt.Set(slot, segment, error));
    segment.limit = 0x100;
    CHECK(!ldt.Set(slot, segment, error));
    segment.base = GuestMemory::Size - 0x100800;
    segment.limit = 0x100001; // counted in pages: up to 100FFFh
    CHECK(!ldt.Set(slot, segment, error));
    segment.base = 0xfffff000;
    CHECK(!ldt.Set(slot, segment, error));
    segment.base = 0;
    segment.limit = 0xffffffff;
    CHECK(!ldt.Set(slot, segment, error));
    segment.limit = GuestMemory::Size - 1; // all of it, counted in pages
    CHECK(ldt.Set(slot, segment, error));
    CHECK(ldt.Pointer(Ldt::Selector(slot), GuestMemory::Size - 1, 1));
}

// A segment freed while its selector is still in ES: ES becomes 0.
void FreedSelector()
{
    Events program(Flags);
    program.guest.cpu.registers.es = Ldt::Selector(program.guest.ldt.Allocate() + 1);
    program.guest.on_interrupt = [](Guest &, unsigned number) { return number != ExitInterrupt; };
    program.Finish();
    EQUAL(program.guest.cpu.registers.es, 0);
}

// A crash of the host itself stays a crash, with its own signal.
void HostCrash()
{
    const pid_t child = fork();
    if (!child)
    {
        Events program(Flags);
        program.guest.on_interrupt = [](Guest &, unsigned) {
            int *volatile nowhere = nullptr;
            *nowhere = 1; // NOLINT(clang-analyzer-core.NullDereference): the crash this test is about
            return true;
        };
        program.guest.Run();
        std::_Exit(0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    CHECK(WIFSIGNALED(status));
    EQUAL(WTERMSIG(status), SIGSEGV);
}

// Which ones the original skips is measured by tests/kernel/ignore.asm.
void SkippableInstructions()
{
    static constexpr struct
    {
        unsigned length; // 0: it cannot be skipped
        std::array<uint8_t, LongestInstruction> code;
    } cases[] = {
        {3, {0xa3, 0xf0, 0xff}},                               // mov [0xfff0], ax
        {3, {0x26, 0x8b, 0x07}},                               // mov ax, [es:bx]
        {4, {0x8b, 0x1e, 0xf0, 0xff}},                         // mov bx, [0xfff0]
        {5, {0x26, 0x88, 0x97, 0x34, 0x12}},                   // mov [es:bx+0x1234], dl
        {5, {0x26, 0xc6, 0x40, 0x05, 0x07}},                   // mov byte [es:bx+si+5], 7
        {5, {0x26, 0x81, 0x07, 0x34, 0x12}},                   // add word [es:bx], 0x1234
        {4, {0x26, 0x83, 0x07, 0x05}},                         // add word [es:bx], 5
        {4, {0x26, 0xf6, 0x07, 0x05}},                         // test byte [es:bx], 5
        {5, {0x26, 0xf7, 0x07, 0x34, 0x12}},                   // test word [es:bx], 0x1234
        {3, {0x26, 0xf7, 0x17}},                               // not word [es:bx]
        {8, {0x66, 0x26, 0xc7, 0x07, 0x78, 0x56, 0x34, 0x12}}, // mov dword [es:bx], 0x12345678
        {5, {0x66, 0x26, 0x0f, 0xb6, 0x0f}},                   // movzx ecx, byte [es:bx]
        {6, {0x67, 0x26, 0x8b, 0x44, 0x4b, 0x10}},             // mov ax, [es:ebx+ecx*2+0x10]
        {8, {0x67, 0x8b, 0x04, 0x4d, 0x10, 0, 0, 0}},          // mov ax, [ecx*2+0x10]
        {7, {0x67, 0x8b, 0x05, 0x10, 0, 0, 0}},                // mov ax, [dword 0x10]
        {6, {0x67, 0xa1, 0x10, 0, 0, 0}},                      // mov ax, [dword 0x10], the short form
        {2, {0x8e, 0xc3}},                                     // mov es, bx
        {1, {0x07}},                                           // pop es
        {2, {0x0f, 0xa1}},                                     // pop fs
        {1, {0xd7}},                                           // xlatb
        {2, {0xff, 0x17}},                                     // call [bx]
        {0, {0xff, 0x1f}},                                     // call far [bx]
        {0, {0xff, 0x37}},                                     // push word [bx]
        {0, {0xa5}},                                           // movsw
        {0, {0xf3, 0x26, 0xa5}},                               // rep es movsw
        {0, {0x69, 0x0f, 0x03, 0x00}},                         // imul cx, [bx], 3
        {0, {0xf0, 0xff, 0x07}},                               // lock inc word [bx]
        {0, {0xd9, 0x07}},                                     // fld dword [bx]
        {0, {0xcb}},                                           // retf
        {0, {0x0f, 0x0b}},                                     // ud2
        {0, {0x26, 0x26, 0x26, 0x26, 0x26, 0x26, 0x26, 0x26, 0x26, 0x26, 0x26, 0x26, 0x26, 0x26, 0x26}},
    };
    for (const auto &[length, code] : cases)
        EQUAL(SkippableLength(code), length);
}

const Test tests[] = {
    {"calls", Calls},
    {"unknown_stub", UnknownStub},
    {"not_present_segments", NotPresentSegments},
    {"not_present_stack", NotPresentStack},
    {"not_present_unserved", NotPresentUnserved},
    {"general_protection", GeneralProtection},
    {"write_to_code", WriteToCode},
    {"bad_selector", BadSelectorValue},
    {"bios_data_selector", BiosDataSelector},
    {"divide_by_zero", DivideByZero},
    {"invalid_instruction", InvalidInstruction},
    {"skippable_instructions", SkippableInstructions},
    {"stack_segment_limit", StackSegmentLimit},
    {"port_access", PortAccess},
    {"software_interrupts", SoftwareInterrupts},
    {"no_linux_calls", NoLinuxCalls},
    {"interrupt_flag", InterruptFlag},
    {"break_after_sti", BreakAfterSti},
    {"break_after_a_time", BreakAfterATime},
    {"alignment_flag", AlignmentFlag},
    {"floating_point", FloatingPoint},
    {"break_in", BreakIn},
    {"break_before_run", BreakBeforeRun},
    {"break_races", BreakRaces},
    {"speed", Speed},
    {"descriptors", Descriptors},
    {"segments_stay_inside", SegmentsStayInside},
    {"freed_selector", FreedSelector},
    {"host_crash", HostCrash},
};

} // namespace

int main(int argc, char **argv)
{
    if (argc < 2)
        return std::fprintf(stderr, "usage: test_cpu FIXTURES [NAME]\n"), 2;
    fixtures = argv[1];
    return RunTests(tests, argc > 2 ? argv[2] : nullptr);
}
