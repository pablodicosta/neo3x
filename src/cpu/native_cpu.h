// SPDX-License-Identifier: GPL-2.0-or-later
// Runs the guest's 16-bit protected-mode code directly on the processor, in
// this thread, until it does something the host has to serve.
// docs/CPU.md explains how, and what Linux and the processor do.
#pragma once
#include <chrono>
#include <cstdint>
#include <string>
#include <sys/user.h>
#include <time.h> // IWYU pragma: keep (timer_t)
#include "cpu/ldt.h"

namespace neo3x
{

struct Registers
{
    uint32_t eax = 0, ecx = 0, edx = 0, ebx = 0, esp = 0, ebp = 0, esi = 0, edi = 0;
    uint32_t eip = 0, eflags = 0;
    uint16_t es = 0, cs = 0, ss = 0, ds = 0, fs = 0, gs = 0;
    static constexpr uint32_t Carry = 1, Zero = 0x40, Trap = 0x100;

    uint16_t ax() const { return uint16_t(eax); }
    uint16_t bx() const { return uint16_t(ebx); }
    uint16_t cx() const { return uint16_t(ecx); }
    uint16_t dx() const { return uint16_t(edx); }
    uint16_t sp() const { return uint16_t(esp); }
    uint16_t ip() const { return uint16_t(eip); }
    // Set the low half and keep the high one, as 16-bit instructions do.
    static void Low(uint32_t &reg, uint16_t value) { reg = (reg & 0xffff0000) | value; }
};

struct Event
{
    enum Kind
    {
        Interrupt,  // INT n (number); IP is after the instruction
        NotPresent, // a segment (selector) that is not present; IP is at the instruction
        Exception,  // any other fault: number is the vector; IP is at the instruction
        Break,      // Cpu::Break
        HostError,  // the guest cannot run at all: Cpu::Error says why
    } kind = HostError;
    unsigned number = 0;
    uint32_t error = 0;    // the processor's error code
    uint16_t selector = 0; // of NotPresent
    uint32_t address = 0;  // guest linear address of a page fault
};

class Cpu
{
  public:
    explicit Cpu(const Ldt &table) : ldt(table) {}
    Cpu(const Cpu &) = delete;
    Cpu &operator=(const Cpu &) = delete;
    ~Cpu();

    // Binds the guest to the calling thread, which is the one to call Run.
    // One Cpu per process.
    bool Initialize(std::string &error);

    // Runs from `registers` until an event. May be called again from the code
    // that serves an event (docs/CPU.md, "Calling the guest").
    Event Run();

    // From any thread or signal handler: makes Run return Event::Break soon,
    // at once if it is not running. While the guest has interrupts off, that
    // waits until they are on again.
    void Break();
    // The same once, after this time. A new time replaces the one before.
    void BreakIn(std::chrono::nanoseconds time);

    const std::string &Error() const { return failure; }

    Registers registers;
    user_fpregs_struct fpu = {};
    // The guest's interrupt flag. CLI and STI change it; the processor's own
    // stays set, so PUSHF always shows interrupts as enabled.
    bool interrupts_enabled = true;

  private:
    bool Loadable(uint16_t selector, bool stack, Event &event) const;
    bool PrepareSegments(Event &event);
    Event Fail(const std::string &reason);

    const Ldt &ldt;
    std::string failure;
    bool initialized = false;
    bool break_held = false; // one came while interrupts were off
    timer_t timer = {};
    void *signal_stack = nullptr;
    void *entry_page = nullptr;
};

} // namespace neo3x
