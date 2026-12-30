<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# The native CPU core

How neo3x runs Windows' 16-bit code directly on the processor (`src/cpu/`),
and what we found out about Linux and the processor on the way. Every fact
marked *(tested)* has a test in `tests/cpu/`.

## The parts

| File | What it does |
|---|---|
| `memory` | The guest's memory: 64 MB at host address 10000000h, which is guest linear 0. (Linux does not let a program map its first 64 KB, so guest addresses cannot be host addresses.) |
| `ldt` | The guest's segments: descriptors in this process's LDT, set with `modify_ldt`, and a copy to read from. Refuses any segment that would reach outside the guest's memory *(tested)*. |
| `bridge.S` | The way into 16-bit code and out again. |
| `native_cpu` | `Cpu::Run`: runs the guest until something happens, and says what. |
| `guest` | Stubs (16-bit code calls C++), `CallFar` (C++ calls 16-bit code), and the hooks for interrupts, missing segments and breaks. |

## In and out

- **In:** `neo3x_enter` saves the host's registers, loads the guest's and ends
  with `IRETQ` to a 16-bit code segment.
- **Out:** always by a signal. 16-bit code cannot call 64-bit code by accident,
  and everything the host has to serve (`INT`, `CLI`, a missing segment, a
  fault) is a fault in ring 3. The handler copies the registers and sends the
  thread to `neo3x_leave`, which returns to `Cpu::Run` as if `neo3x_enter` had
  returned. So the C++ code that serves an event is ordinary code, not a signal
  handler: it may allocate, take locks, and run the guest again.
- **Cost:** 3.3 microseconds for a call out and back (i7-11800H, Linux 7.2;
  the test `speed` prints it), so about 300,000 calls a second. Neo98 has a
  faster way for frequent calls, a far jump straight into 64-bit code. We add
  it only if a measurement asks for it.

## What Linux reports

*(tested; the signal names seen with strace)*

| 16-bit code does | Signal | Trap | Error code |
|---|---|---|---|
| `INT n` | SIGSEGV | 13 | n × 8 + 2; IP at the instruction |
| `INT 3`, `INTO` | SIGTRAP, SIGSEGV | 3, 4 | 0; IP after the instruction |
| `CLI`, `STI`, `HLT`, `IN`, `OUT` | SIGSEGV | 13 | 0 |
| access past a segment's end, write to code | SIGSEGV | 13 | 0 |
| loads a selector that names nothing | SIGSEGV | 13 | the selector, without its two RPL bits |
| touches a segment that is not present | SIGBUS | 11 | the selector, without its two RPL bits |
| the same, for SS | SIGBUS | 12 | the selector, likewise |
| stack access past the segment's end | SIGBUS | 12 | 0 |
| division by zero | SIGFPE | 0 | 0 |
| invalid instruction | SIGILL | 6 | 0 |
| misaligned access with the AC flag set | SIGBUS | 17 | 0 |

A segment that is not present needs nothing special: the host supplies it and
the instruction runs again. This works for `MOV`, `POP`, `LES`, far calls, and
for a return into a code segment that was discarded meanwhile *(tested)*.

After a fault that nobody handles, the user can choose "Ignore": the program goes
on behind the instruction. `src/cpu/instruction.cpp` knows how long it is, for
the instructions that Windows 3.1 skips (docs/KERNEL.md, "Boxes for errors").

## Traps we stepped around

- **The high word of ESP.** `IRETQ` to a 16-bit stack loads SP only; bits 16
  to 31 of ESP keep the host's value, which 386 code using ESP would trip over.
  We enter from a small stack at a multiple of 4 GB, whose bits 16 to 31
  are zero *(tested)*: the first one that is free, because a sanitizer build has its own
  memory at the lowest. Neo98 lists this as a known gap.
- **Thread-local storage.** A signal handler starts with the guest's FS, and so
  without the host's thread-local storage: C++ would crash. `neo3x_signal`
  restores it first.
- **INT 80h is a Linux system call.** From 16-bit code too. Linux's "syscall
  user dispatch" turns it into a signal for all addresses below 4 GB, so stray
  Windows code cannot make system calls *(tested)*. `SYSENTER` is not covered.
- **The alignment flag.** Programs set AC to tell a 486 from a 386. Windows 3.1
  leaves alignment checks off; Linux has them on, so the next misaligned access
  faults. We clear AC and go on *(tested)*, which makes such a test see a 386.
- **CLI and STI.** They fault, and we keep the flag ourselves
  (`Cpu::interrupts_enabled`). `PUSHF` always shows interrupts as enabled. A break that
  comes while the flag is off is kept, and is given after the `STI` *(tested)*.
- **Selector 0040h.** On a real PC under Windows it reaches the BIOS data, and
  programs use it directly, without asking KERNEL. On Linux it is one of the
  kernel's own descriptors: loading it faults, with error code 0040h *(tested)*.
  KERNEL serves that fault (`Kernel::LoadBiosSelector`): it carries out the `MOV`, `POP`, `LES`
  or `LDS` with a selector of its own for the same place. Tested in the program `timers`.
- **A break against the way in.** A break signal that arrives between "is one
  waiting?" and `IRETQ` would be lost until the next event. The handler knows
  that stretch of code and leaves it at once *(tested with 50,000 breaks at
  random moments)*. Breaks that come faster than the guest can start leave it no
  turn at all, so a timer must not be faster than some 10 microseconds.
- **A clock without a thread.** `Cpu::BreakIn` asks for a break after a time, with a POSIX
  timer that signals the guest's thread (`SIGEV_THREAD_ID`). It is set again after each break, so
  a late one cannot pile up; the time given last counts *(tested)*.

## Calling the guest from C++

`Guest::CallFar` runs a 16-bit function and waits for its return, also while a
call from the guest is being served (KERNEL does this for library entry points,
callbacks and signals to USER). It takes a complete set of registers, because
such functions expect DS, CX, SI, DI and others to be set.

The C++ function waits on the host's stack meanwhile. If the 16-bit function
yields to another task, the two host stacks must not mix, so each Windows task
has its own (`ucontext`, `src/kernel/task.cpp`). A task that ends in the middle
of such calls throws `TaskEnd`, which unwinds its host stack to the place where
it was started.

**Stubs:** a C++ function gets its arguments copied, and the stack already
without them, before it runs: what it calls may use the stack, and it may
switch to another task.

**A fault** goes to `Guest::on_exception` first. KERNEL looks there for a `__GP` table
(docs/KERNEL.md), calls the function that a program set for such faults, or ends the task; what nobody handles stops `CallFar` and is reported.

## Not a sandbox

Segment limits keep ordinary programs inside the guest's memory. A hostile
program could still load one of Linux's own flat selectors (0023h, 002Bh) and
reach the host's memory below 4 GB. neo3x protects against accidents, not
against attacks.
