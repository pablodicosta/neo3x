<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# What Windows 3.1 needs of KERNEL

neo3x replaces KRNL386 and keeps USER, GDI and the programs original
(docs/ARCHITECTURE.md). This page collects what they expect of KERNEL beyond
its documented functions. It is a first survey; M2 completes it with
measurements in the reference VM.

## How we find out

In this order, and only as far as needed:

1. **Published descriptions:** the SDK and DDK, books, articles, and other
   free implementations.
2. **Behaviour:** test programs on the original KRNL386 in the reference VM,
   and watching which memory USER and GDI read.
3. **Disassembly,** for what is still open: only how USER, GDI and the programs
   use KERNEL, in the user's own copy. KRNL386 itself, which neo3x replaces, is
   studied by its behaviour and from published descriptions, not disassembled.

This page records facts (offsets, meanings, order of calls) in our own words,
with their source; no Microsoft code. Leaked Microsoft source is never used.

## Private entries USER and GDI import

Read from the import tables of an installed Windows 3.1:

| Entry | Used by | Meaning (Wine's names and behaviour, to be measured) |
|---|---|---|
| ExitKernel.2 | USER | ends Windows |
| SetTaskQueue.34, GetTaskQueue.35 | USER | store and return a task's queue handle |
| GetTaskQueueDS.118, GetTaskQueueES.119 | USER | load the current task's queue into DS or ES |
| GetCurrentTask.36 | USER, GDI | task handle in AX; Wine also returns the first task in DX |
| SetTaskSignalProc.38 | USER | the function KERNEL calls on task events |
| DirectedYield.150, OldYield.117 | USER; TOOLHELP; MMTASK | give up the processor |
| GetTaskDS.155 | USER | |
| Reserved1.77, Reserved2.78, Reserved5.87 | GDI | AnsiNext, AnsiPrev, lstrcmp |
| K327.327 | USER, GDI | parameter error handler; takes its arguments in registers |
| FileCDR.130 | USER, WINFILE | |
| GetHeapSpaces.138, WriteOutProfiles.315, DiagOutput.340, BUNNY_351.351 | USER | |
| DirectResAlloc.168 | USER, SHELL, WINHELP | |
| DoSignal.139 | KEYBOARD | |
| GetAppCompatFlags.354 | USER, GDI, COMM | |

**No module of the installation imports THHOOK.332,** the published way to
KERNEL's global variables (heap, module list, task list). GlobalMasterHandle.28,
which leads to the global heap, is imported only by TOOLHELP.

## The task database

One block per task, whose selector is the task handle. Its layout is public:
Wine's `task.h` gives every field and cites "Windows Internals", and notes that
the 16-bit OLE 2 libraries read it directly. neo3x keeps this layout.

What USER and GDI do with a task handle, right after the 11 places where they
ask for the current one: they store it, compare it with zero or pass it on to
another function. None reads the block within the next few instructions, and
neither module compares the block's `TD` signature directly. **Still open:**
whether they read it later through a handle they stored, or through the
first-task handle.

## The task queue

USER owns it. USER allocates the block (6Eh bytes plus the messages, shared and
zeroed), hands its handle to KERNEL with SetTaskQueue, and reads and writes its
fields itself. KERNEL keeps the handle, at 20h in the task database. Its other
fields matter to neo3x only if KERNEL has to read them (open).

## Calls from KERNEL into USER

- **Signals:** KERNEL calls the function given to SetTaskSignalProc. Wine's
  codes: 20h task ends, 40h library loaded, 80h library unloaded, 666h
  protection fault. Order of the arguments in Wine: queue, instance, 0, code,
  task or module. When Windows 3.1 sends each one: open.
- **Resources:** USER registers its own loaders with SetResourceHandler, for a
  program of version 3.00 or later; KERNEL calls them when it loads such a
  resource.

## Open questions for M2

1. Do USER and GDI read the task database, module tables or heap structures
   through stored handles? Watch those blocks in the reference VM.
2. The scheduler: event counts, priorities, and what GetMessage relies on.
3. The registers and memory USER, GDI and the drivers expect when they start,
   and the order in which modules are loaded.
4. When each signal is sent.
5. TOOLHELP: confirm that it needs KRNL386's own structures (it imports
   GlobalMasterHandle and DirectedYield), and so has to be rewritten.

## Prior work

- We found no project that runs the original USER and GDI on another KERNEL.
  Wine and Sun's Wabi replaced all three. In Wine, SetTaskQueue is a stub, so
  Wine's KERNEL alone would not carry the original USER.
- Neo98 has its own 16-bit KERNEL, also with its own USER.

## Sources

- Wine, `include/task.h` (revision 77c3055), `dlls/krnl386.exe16/task.c`
  (88a0161, LGPL-2.1-or-later), `kernel16_private.h` and `krnl386.exe16.spec`
  (master): read for facts, no code copied.
- To read, not yet consulted: Matt Pietrek, *Windows Internals* (1993), on
  KERNEL, the scheduler and messaging; Schulman, Maxey and Pietrek,
  *Undocumented Windows* (1992); Pietrek, "Inside the Windows Scheduler",
  Dr. Dobb's Journal, August 1992.
