// SPDX-License-Identifier: GPL-2.0-or-later
// Adapted for neo3x (2026-12-29) from Neo98's tools/host_direct_cpu.inc: the
// signal handler, and the setup of the signals, their stack and the system
// call dispatch. The rest is neo3x's own.
#include "cpu/native_cpu.h"
#include <algorithm>
#include <asm/hwcap2.h>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <signal.h>
#include <string>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include "cpu/bridge.h"
#include "cpu/ldt.h"
#include "cpu/memory.h"

#ifndef PR_SET_SYSCALL_USER_DISPATCH
#define PR_SET_SYSCALL_USER_DISPATCH 59
#define PR_SYS_DISPATCH_OFF 0
#define PR_SYS_DISPATCH_ON 1
#endif

// bridge.S reads CS of the interrupted code at this offset.
static_assert(offsetof(ucontext_t, uc_mcontext) + offsetof(mcontext_t, gregs) + REG_CSGSFS * sizeof(greg_t) == 184);

namespace neo3x
{

namespace
{

constexpr unsigned HostCode = 0x33; // CS of 64-bit programs on Linux
constexpr uint64_t FourGigabytes = 1ull << 32;
constexpr uintptr_t LastPlace = uintptr_t(1) << 46;
constexpr size_t PageSize = 4096, SignalStackSize = 256 * 1024;
// The flags a program can change itself: CF PF AF ZF SF TF DF OF NT AC ID.
constexpr uint32_t GuestFlags = 0x244dd5, AlwaysSet = 0x202, AlignmentCheck = 0x40000;

enum Vector : unsigned
{
    Breakpoint = 3,
    Overflow = 4,
    InvalidOpcode = 6,
    SegmentNotPresent = 11,
    StackFault = 12,
    GeneralProtection = 13,
    PageFault = 14,
    Alignment = 17,
};
constexpr uint64_t ErrorFromInt = 2; // of #GP: the selector field is an interrupt number

struct sigaction previous[NSIG];

int BreakSignal() { return SIGRTMIN + 1; }

} // namespace

} // namespace neo3x

extern "C" int neo3x_handle_signal(int signal, siginfo_t *, void *opaque, BridgeFrame *live)
{
    using namespace neo3x;
    // Only async-signal-safe calls here: a break can come at any point.
    auto &context = *static_cast<ucontext_t *>(opaque);
    auto &r = context.uc_mcontext.gregs;
    const auto ip = uint64_t(r[REG_RIP]);
    const unsigned cs = unsigned(r[REG_CSGSFS]) & 0xffff;
    const bool in_guest = live && cs != HostCode;
    const bool entering = live && !in_guest && ip >= reinterpret_cast<uintptr_t>(neo3x_enter) &&
                          ip < reinterpret_cast<uintptr_t>(neo3x_enter_end);
    if (!in_guest && !entering)
    {
        if (signal == BreakSignal())
        {
            neo3x_break_pending = 1;
            return 0;
        }
        // A fault of the host itself: as if neo3x had no handler.
        sigaction(signal, &previous[signal], nullptr);
        syscall(SYS_tgkill, getpid(), syscall(SYS_gettid), signal);
        return 0;
    }
    if (in_guest)
    {
        constexpr int order[] = {REG_RAX, REG_RCX, REG_RDX, REG_RBX, REG_RSP, REG_RBP, REG_RSI, REG_RDI};
        for (unsigned i = 0; i < 8; ++i)
            live->gpr[i] = uint32_t(r[order[i]]);
        live->ip = uint32_t(ip);
        live->flags = uint64_t(r[REG_EFL]);
        live->segments[1] = cs;
        live->segments[2] = uint64_t(r[REG_CSGSFS]) >> 48;
        // DS, ES, FS and GS: bridge.S, on entry to this handler.
        if (context.uc_mcontext.fpregs)
            std::memcpy(&live->guest_fp, context.uc_mcontext.fpregs, sizeof live->guest_fp);
    }
    live->event = signal == BreakSignal() ? EVENT_BREAK : in_guest ? EVENT_SIGNAL : EVENT_ENTRY_FAULT;
    live->signal = uint64_t(signal);
    live->trap = uint64_t(r[REG_TRAPNO]);
    live->error = uint64_t(r[REG_ERR]);
    live->address = uint64_t(r[REG_CR2]);
    r[REG_RIP] = greg_t(reinterpret_cast<uintptr_t>(neo3x_leave));
    r[REG_RSP] = greg_t(live->host_sp);
    r[REG_R12] = greg_t(reinterpret_cast<uintptr_t>(live));
    r[REG_EFL] = AlwaysSet;
    r[REG_CSGSFS] = greg_t(HostCode | uint64_t(live->host_ss) << 48);
    context.uc_flags |= 6; // UC_SIGCONTEXT_SS, UC_STRICT_RESTORE_SS: load SS as given
    return 1;
}

namespace neo3x
{

bool Cpu::Initialize(std::string &error)
{
    const auto fail = [&](const char *what) {
        error = std::string(what) + ": " + std::strerror(errno);
        return false;
    };
    if (!(getauxval(AT_HWCAP2) & HWCAP2_FSGSBASE))
    {
        error = "neo3x needs a processor with the FSGSBASE instructions (Intel Ivy Bridge, AMD Zen, or newer) "
                "and Linux 5.11 or newer";
        return false;
    }
    // One page whose address has zeros in bits 16 to 31: bridge.S.
    void *wanted = nullptr;
    entry_page = MAP_FAILED;
    for (uintptr_t place = FourGigabytes; entry_page != wanted && place < LastPlace; place *= 2)
    {
        wanted = reinterpret_cast<void *>(place);
        entry_page = mmap(wanted, PageSize, PROT_READ | PROT_WRITE,
                          MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    }
    if (entry_page != wanted)
        return fail("cannot map the stack for the way into 16-bit code");
    signal_stack = mmap(nullptr, SignalStackSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (signal_stack == MAP_FAILED)
        return fail("cannot map the stack for signals");
    stack_t stack = {};
    stack.ss_sp = signal_stack;
    stack.ss_size = SignalStackSize;
    if (sigaltstack(&stack, nullptr))
        return fail("cannot give signals their own stack (sigaltstack)");
    neo3x_guest_thread = uint64_t(syscall(SYS_gettid));
    for (int signal : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGSYS, BreakSignal()})
    {
        struct sigaction action = {};
        action.sa_sigaction = neo3x_signal;
        action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART;
        sigemptyset(&action.sa_mask);
        if (sigaction(signal, &action, &previous[signal]))
            return fail("cannot handle the signals of 16-bit code (sigaction)");
    }
    // INT 80h is Linux's 32-bit system call. From guest addresses it raises
    // SIGSYS instead, so that Windows code cannot reach the kernel by accident.
    if (prctl(PR_SET_SYSCALL_USER_DISPATCH, PR_SYS_DISPATCH_ON, FourGigabytes,
              std::numeric_limits<unsigned long>::max() - FourGigabytes, nullptr))
        return fail("cannot keep 16-bit code from making Linux system calls, which needs Linux 5.11 or newer "
                    "(PR_SET_SYSCALL_USER_DISPATCH)");
    struct sigevent wake = {};
    wake.sigev_notify = SIGEV_THREAD_ID;
    wake.sigev_signo = BreakSignal();
    wake._sigev_un._tid = pid_t(neo3x_guest_thread);
    if (timer_create(CLOCK_MONOTONIC, &wake, &timer))
        return fail("cannot make the timer that interrupts 16-bit code (timer_create)");
    fpu.cwd = 0x37f;
    fpu.mxcsr = 0x1f80;
    initialized = true;
    return true;
}

Cpu::~Cpu()
{
    if (!initialized)
        return;
    timer_delete(timer);
    prctl(PR_SET_SYSCALL_USER_DISPATCH, PR_SYS_DISPATCH_OFF, 0, 0, nullptr);
    for (int signal : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGSYS, BreakSignal()})
        sigaction(signal, &previous[signal], nullptr);
    stack_t off = {};
    off.ss_flags = SS_DISABLE;
    sigaltstack(&off, nullptr);
    munmap(signal_stack, SignalStackSize);
    munmap(entry_page, PageSize);
}

void Cpu::Break() { syscall(SYS_tgkill, getpid(), pid_t(neo3x_guest_thread), BreakSignal()); }

void Cpu::BreakIn(std::chrono::nanoseconds time)
{
    const auto wait = std::max<int64_t>(time.count(), 1); // 0 would stop the timer
    const itimerspec once = {{0, 0}, {time_t(wait / 1'000'000'000), long(wait % 1'000'000'000)}};
    timer_settime(timer, 0, &once, nullptr);
}

Event Cpu::Fail(const std::string &reason)
{
    failure = reason;
    return {};
}

// Fills CS and SS faults into `event`. The processor would raise them at the
// IRETQ, inside the host.
bool Cpu::Loadable(uint16_t selector, bool stack, Event &event) const
{
    const Segment *segment = ldt.Find(selector);
    if (segment && (stack ? !segment->code && segment->writable : segment->code))
    {
        if (segment->present)
            return true;
        event = {Event::NotPresent, stack ? StackFault : SegmentNotPresent, selector & 0xfffcu, selector, 0};
        return false;
    }
    event = {Event::Exception, GeneralProtection, selector & 0xfffcu, 0, 0};
    return false;
}

// Returns true with an event when the guest cannot go on with its segments.
bool Cpu::PrepareSegments(Event &event)
{
    Registers &r = registers;
    // Code and stack selectors of a ring 3 program carry RPL 3.
    r.cs |= 3;
    r.ss |= 3;
    if (!Loadable(r.cs, false, event) || !Loadable(r.ss, true, event))
        return true;
    for (uint16_t *selector : {&r.es, &r.ds, &r.fs, &r.gs})
    {
        const Segment *segment = ldt.Find(*selector);
        if (segment && !segment->present)
        {
            event = {Event::NotPresent, SegmentNotPresent, *selector & 0xfffcu, *selector, 0};
            return true;
        }
        // A segment freed while its selector was still in a register.
        if (!segment || (segment->code && !segment->readable))
            *selector = 0;
    }
    return false;
}

Event Cpu::Run()
{
    if (!initialized || uint64_t(syscall(SYS_gettid)) != neo3x_guest_thread)
        return Fail("the guest runs only on the thread that initialized it");
    Registers &r = registers;
    uint32_t *const general[] = {&r.eax, &r.ecx, &r.edx, &r.ebx, &r.esp, &r.ebp, &r.esi, &r.edi};
    uint16_t *const segments[] = {&r.es, &r.cs, &r.ss, &r.ds, &r.fs, &r.gs};
    for (;;)
    {
        Event event;
        if (break_held && interrupts_enabled)
        {
            break_held = false;
            event.kind = Event::Break;
            return event;
        }
        if (PrepareSegments(event))
            return event;
        BridgeFrame frame;
        for (unsigned i = 0; i < 8; ++i)
            frame.gpr[i] = *general[i];
        for (unsigned i = 0; i < 6; ++i)
            frame.segments[i] = *segments[i];
        frame.ip = r.eip;
        frame.flags = (r.eflags & GuestFlags) | AlwaysSet;
        frame.guest_fp = fpu;
        frame.entry_stack = reinterpret_cast<uintptr_t>(entry_page) + PageSize;

        neo3x_enter(&frame);

        for (unsigned i = 0; i < 8; ++i)
            *general[i] = uint32_t(frame.gpr[i]);
        for (unsigned i = 0; i < 6; ++i)
            *segments[i] = uint16_t(frame.segments[i]);
        r.eip = uint32_t(frame.ip);
        r.eflags = uint32_t(frame.flags & GuestFlags) | AlwaysSet;
        fpu = frame.guest_fp;

        if (frame.event == EVENT_BREAK)
        {
            neo3x_break_pending = 0;
            break_held = true; // for the next round, or the one after STI
            continue;
        }
        const unsigned trap = unsigned(frame.trap);
        const auto error = uint32_t(frame.error);
        if (frame.event == EVENT_SIGNAL)
        {
            if (frame.signal == SIGSYS)
            {
                const uint8_t *before = ldt.Pointer(r.cs, r.eip - 2, 2);
                if (before && before[0] == 0xcd)
                    return {Event::Interrupt, before[1], 0, 0, 0};
                return {Event::Exception, InvalidOpcode, 0, 0, 0};
            }
            if (trap == Breakpoint || trap == Overflow)
                return {Event::Interrupt, trap, 0, 0, 0};
            if (trap == Alignment)
            {
                // Windows runs with alignment checks off; Linux has them on,
                // for programs that set the AC flag (a test for a 486 does).
                r.eflags &= ~AlignmentCheck;
                continue;
            }
            const uint8_t *code = trap == GeneralProtection ? ldt.Pointer(r.cs, r.eip, 1) : nullptr;
            if (code && error & ErrorFromInt && *code == 0xcd)
            {
                r.eip = uint16_t(r.eip + 2);
                return {Event::Interrupt, error >> 3, 0, 0, 0};
            }
            if (code && !error && (*code == 0xfa || *code == 0xfb)) // CLI, STI
            {
                interrupts_enabled = *code == 0xfb;
                r.eip = uint16_t(r.eip + 1);
                continue;
            }
        }
        // #SS with a selector: SS was loaded with a segment that is not present.
        if (trap == SegmentNotPresent || (trap == StackFault && error))
            return {Event::NotPresent, trap, error, uint16_t(error | 3), 0};
        return {Event::Exception, trap, error, 0,
                trap == PageFault ? uint32_t(frame.address - GuestMemory::HostBase) : 0};
    }
}

} // namespace neo3x
