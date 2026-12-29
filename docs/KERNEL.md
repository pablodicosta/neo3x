<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# What Windows 3.1 needs of KERNEL

neo3x replaces KRNL386 and keeps USER, GDI and the programs original
(docs/ARCHITECTURE.md). This page collects what they expect of KERNEL beyond
its documented functions: the private interface.

## The result

**USER, GDI and the programs depend on little of KRNL386's inside.** Besides
calling its functions, they need these, and all of them are published layouts:

| They use directly | Who | What must stay as it was |
|---|---|---|
| the local heap | GDI all the time; USER, COMMDLG and programs | the handle table's entries, the block headers, the freeze count |
| the first 16 bytes of a data segment | programs, COMMDLG, USER, GDI | where the local heap and the stack limits are |
| the program segment prefix (PSP) | programs, COMMDLG, USER | 2Ch environment, 80h command line and disk transfer area |
| the registers at the start of a module | all | the table below |
| the registers a KERNEL function leaves alone | USER, drivers, programs | "Registers" below |
| `__GP`, a table of places where a fault is expected | USER, GDI | "When something goes wrong" below |
| the task database, the module tables | **only TOOLHELP** | 2Ah in the task database; the segment table |

Neither USER nor GDI read or wrote a task database, a module table or KERNEL's
variables, from their start until Windows ended. (USER's 16 accesses to KERNEL's
data segment were pushes and pops during the start: the boot stack lies there.)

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
Marks: *(UW)* and *(WI)* are the two books under Sources, *(w16)* a test that w16
reports from the original Windows 3.1. What has no mark we measured. Only our own
measurements are certain; the others are tested in M3.

## How it was measured

`tools/w31probe.py` (docs/DEVTOOLS.md) runs Windows 3.1 in the reference VM with
a QEMU plugin that watches all code outside KERNEL: its calls to KERNEL, KERNEL's
calls back, its reads and writes in the blocks KERNEL manages, and its `INT`,
`IN`, `OUT`, `CLI` and `STI`. The session starts Windows and Dr. Watson,
opens and closes Notepad (with its Open dialog and the clipboard), Calculator, File
Manager, Control Panel, Paintbrush, Solitaire and Write, and exits: 63,605 calls
to 131 different KERNEL functions. The kernel that runs is KRNL386: the calls arrive
at its entry addresses, which are not those of KRNL286.

**What this does not show:**

- Paths the session did not take: printing, OLE, Help, errors (USER and GDI never
  called K327 or LogError), memory so low that blocks are discarded, DOS programs.
- The structure of KERNEL's global heap is not recognized by the probe. The only
  published ways to it are THHOOK, which no module imports, and
  GlobalMasterHandle, which only TOOLHELP does.
- The original drivers were watched too, but neo3x replaces them. The VGA driver
  borrows the first 16 bytes of the running program's stack segment while it
  draws text, and restores them.

## Private entries USER and GDI import

Read from the import tables of an installed Windows 3.1:

| Entry | Used by | Meaning (Wine's names and behaviour, to be measured) |
|---|---|---|
| ExitKernel.2 | USER | ends Windows |
| SetTaskQueue.34, GetTaskQueue.35 | USER | store and return a task's queue handle |
| GetTaskQueueDS.118, GetTaskQueueES.119 | USER | load the current task's queue into DS or ES |
| GetCurrentTask.36 | USER, GDI | task handle in AX; Wine also returns the first task in DX |
| SetTaskSignalProc.38 | USER | the function KERNEL calls on task events; returns 0 |
| DirectedYield.150, OldYield.117 | USER; TOOLHELP; MMTASK | give up the processor |
| GetTaskDS.155 | USER | |
| Reserved1.77, Reserved2.78, Reserved5.87 | GDI | AnsiNext, AnsiPrev, lstrcmp |
| K327.327 | USER, GDI | HandleParamError, the parameter error handler; takes its arguments in registers |
| FileCDR.130 | USER, WINFILE | sets the function called after a program changes files |
| GetHeapSpaces.138, WriteOutProfiles.315, DiagOutput.340, BUNNY_351.351 | USER | |
| DirectResAlloc.168 | USER, SHELL, WINHELP | |
| DoSignal.139 | KEYBOARD | |
| GetAppCompatFlags.354 | USER, GDI, COMM | |

**No module of the installation imports THHOOK.332,** the published way to
KERNEL's global variables (heap, module list, task list). GlobalMasterHandle.28,
which leads to the global heap, is imported only by TOOLHELP.

## The local heap

KERNEL's LocalAlloc family manages a heap inside each module's own data segment.
**GDI does not call LocalLock: it reads the block's address from the handle's
entry (over 210,000 times in the session) and counts the lock itself (over
42,000 times).** It also reads the block headers, which gives it a block's size
without a call. So this layout is part of the interface. Wine describes it and
keeps it "in case something actually relies on this"; something does.

- **Handles:** a multiple of 4 is the address of a fixed block. A multiple of 4
  plus 2 is the address of an entry in the handle table.
- **Entry of the handle table:** 0 word, address of the data; 2 byte, flags;
  3 byte, lock count. *Used: 0 by nearly everybody, 2 by USER, 3 by GDI (read and
  written).* USER also writes 0 and 2, five times in the session.
- **Block:** at a multiple of 4, a header of two words: previous block (the two
  low bits are its type: 0 free, 1 used) and next block. A movable block then has
  a word with its handle, and its data after that, at a multiple of 4 plus 2.
  *Used: the next block, by GDI.*
- **Description of the heap,** at the address found at offset 6 of the segment:
  2 word, freeze count. *COMMDLG and several programs change it themselves.* At
  28h the letters `LH`. The other fields: Wine's `local.c`.

## The start of a data segment

Offsets 2 and 4: stack pointer and segment saved by SwitchStackTo; 6: the local
heap; 8: the atom table; 0Ah: lowest address the stack may use; 0Ch: lowest one it
used; 0Eh: where it began. *Used: 6 and 0Ah by COMMDLG and USER, 2 to 6 by
Paintbrush, 6 by Write and Solitaire, 8 by USER, 0Ah by GDI.*

## Starting modules

**Order:** KERNEL, SYSTEM, KEYBOARD, MOUSE, DISPLAY, SOUND, COMM, the fonts
FONTS and OEMFONTS, GDI, FIXFONTS, USER, the other fonts, then the shell
(PROGMAN) with its libraries. The drivers, GDI and USER start on KERNEL's boot
stack, before there is any program.

| At the start | Library | Program |
|---|---|---|
| DI | instance | instance |
| DS | data segment; without one, the module handle (as DI) | data segment, the same as SS |
| CX | heap size | heap size |
| BX | (left over) | stack size |
| SI | 0 | 0, the previous instance |
| ES | 0 | PSP |
| AX, DX | 1, the same as DS | 0, 0 |
| Returns | AX not 0: it started | does not return |

An instance is the selector of the data segment minus 1 if the segment is
movable, and the selector itself if it is fixed. The same holds for all memory
handles.

A program calls InitTask first. It returns AX = ES = PSP, BX = 80h (or where the
command line begins), CX = room on the stack, DX = how to show the window, and
leaves one word on the stack. (Wine returns 1 in AX.) Then WaitEvent(0) returns 0,
and InitApp gives the task its queue.

**Starting a program:** the starting task calls WinExec, KERNEL loads the module,
asks USER GetFreeSystemResources, and yields; the new task runs InitTask at once.

## Registers

The usual rule is that a function may change AX, BX, CX, DX and ES. Windows'
own modules rely on more: w16 found that the tail of PostQuitMessage broke when
GetTaskQueueDS changed AX, that MOUSE uses ES after GetDOSEnvironment, and Write BX,
CX and ES after GetVersion. Our log shows which functions kept them in every call of
the session (100 functions were called 5 times or more): BX 24, CX 29, ES 33, and DS
all but GetTaskQueueDS. Among them are those USER calls all the time:
GetTaskQueueES, GetTaskQueueDS, WaitEvent, OldYield, GetCurrentTask, GetTaskDS,
GetExeVersion, GetVersion. **neo3x keeps every register a function does not
return something in,** which is always safe: a stub in C++ does so by itself.

## When something goes wrong

The measured session had no errors, so this comes from the books, the files and
w16's tests:

- **A bad pointer.** USER and GDI do not test every pointer; they load it and let the
  processor fault. A module that does this exports a table, `__GP`, of the places where a
  fault is expected. A row has four words: code selector, first offset, offset
  after the last, offset to go on at; a selector of 0 ends the table (UW 212, w16). Checked
  in the files: 121 rows in USER, 69 in GDI, all of this form.
  - KERNEL looks for the table by name, only in KERNEL, USER, GDI, DISPLAY, MMSYSTEM
    and PENWIN (UW 212). HasGPHandler.338 does the same search for an address, and returns
    the offset to go on at, or 0 (UW 293).
  - The code there starts with every register as at the fault, and two more words on the
    stack: the faulting IP, and above it the error code (w16).
  - The function that was called then returns its error value, and the program goes on.
- **A bad handle or value.** USER, GDI and their recovery code call K327 with the error in
  BX. With bit 15 set it is a warning, and K327 returns with every register kept (w16, Wine).
  Otherwise **it does not return: it ends the function that was called.** In Wine it takes
  the frame at BP, goes on at the address in [BP-2] and clears AX, CX, DX and ES. That
  agrees with 3.1, where GDI's TextOut and Polyline return 0 in this case (w16; its
  own K327 does return, and the display driver then faults).
- **A fault in a program:** USER's SysErrorBox shows "NAME caused a General Protection
  Fault in module FILE at SSSS:OOOO.", with the number of the segment, not the selector, and
  only a Close button in Standard mode (w16). KERNEL calls the task's signal function with
  666h, and ends the task with INT 21h 4CFFh (UW 360). The other tasks go on.
- **A division by zero** goes to the task's own INT 0 handler. The one USER sets shows
  "Divide By Zero or Overflow Error" and ends the task with 0 (WI ch. 3, w16).
- **A disk error** (no floppy in the drive): DOS calls INT 24h, and Windows shows a "System
  Error" box ("Cannot read from drive A:"). Meanwhile the byte that GetLpErrMode points to is 1
  (UW 262), and the global heap is frozen (WI ch. 2). With SetErrorMode(1) there is no box and
  a default answer (WI ch. 3). What the program gets back is not described.
- **A missing library:** KERNEL asks for the file in a box, unless SetErrorMode(8000h) was
  called (WI ch. 3).
- **FatalExit and FatalAppExit:** imported by 26 and 23 files.
- **Memory runs out:** "When memory runs out" below.

## The task database

One block per task, whose selector is the task handle; Wine's `task.h` gives every
field. KERNEL and TOOLHELP use it, USER and GDI do not. neo3x keeps the
published layout all the same, because the 16-bit OLE 2 libraries read it (Wine).

- 20h is the queue handle given to SetTaskQueue, 2Ah the function given to
  SetTaskSignalProc *(both seen)*.
- 02h is the saved SS:SP, 06h the number of events, 08h the priority, 18h the flags of
  SetErrorMode (1, 2 and 8000h), 24h and 26h the type and address of the Ctrl-Break handler
  (SetSigHandler), 60h the PSP, FAh the letters `TD` (UW, WI).
- 32h to 4Dh hold the task's own interrupt vectors 00h, 02h, 04h, 06h, 07h, 3Eh and 75h;
  INT 21h 25h and 35h work on them (WI ch. 1, w16).
- Program Manager's block had a second selector. No module used it.

## The task queue and the scheduler

- USER owns the queue. It allocates the block, hands the handle to KERNEL with
  SetTaskQueue, and reads and writes the fields itself.
- **Waiting:** GetMessage yields twice with OldYield (which returned FFFFh in AX
  every time), then calls WaitEvent with its own task, and returns when
  somebody has called PostEvent for it. It calls WaitEvent with interrupts disabled, so
  the idle loop has to enable them (w16).
- **PostEvent is also called at interrupt time:** 9 of 209 calls came on a stack
  outside Windows' own segments, in the middle of other code. Our PostEvent has to
  be safe there.
- **SendMessage to another task:** DirectedYield to it; it answers with a
  DirectedYield back. DirectedYield is OldYield with a task to prefer.
- **Yield** calls USER's UserYield; OldYield does not.
- **Idle:** with no task to run, KERNEL asks USER's IsUserIdle again and again
  (116,461 times in the session; it always answered 1). It answers 0 while a mouse button
  is down, and starts the screen saver (WI ch. 6). Then KERNEL calls INT 28h and INT 2Fh
  1689h.

### Which task runs next

All of this is from WI, chapter 6; w16's traces of 3.1 follow the same rules.

- A task runs only if it has an **event**: a count in its task database.
  PostEvent adds one. WaitEvent takes one; if there is none, it lets others run until there
  is. It returns 0 if it did not have to wait, and not 0 if another task ran (UW 393).
- The tasks are in a list, ordered by **priority**, from -32 (first) to 15. Nearly all
  have 0. SetPriority adds to the priority; it does not set it.
- **The next task** is the one given to DirectedYield, if it has an event; otherwise the
  first in the list that has one. When it is switched to, it moves behind the others of its
  priority, so that they take turns. A new task goes in front of them.
- OldYield, Yield and DirectedYield give the caller an event while they look, and take it
  back after: with no other task ready, they return at once and never idle.
- A new task starts with one event, which its WaitEvent(0) takes.
- **No switch happens** while another task is locked (LockCurrentTask, a system modal
  box) or KERNEL is inside DOS.
- **On a switch** KERNEL writes changed INI files; saves the 16-bit registers on the task's
  stack and the coprocessor's control word in the task database; clears a pending
  coprocessor error and loads the other task's control word. Drive and directory belong
  to each task. DOS is told of the new PSP only when it is next needed.

### Ending a task

INT 21h 4Ch, in this order (WI ch. 3): the display is told to hold repainting; the task's
signal function gets 20h, and USER removes its windows, timers and the rest; its global
memory is freed; it leaves the list; its files are closed; its module is freed, and with it
the libraries nobody else uses (their WEP runs now); its PSP and task database go. The end
runs on another stack than the task's, which is freed on the way. When the last task ends,
Windows ends.

## When memory runs out

Also from the books; the session never ran out of memory.

- **Discardable global blocks** (code, resources) are thrown out, the least recently used
  first. The selector stays valid but is marked not present: code is loaded again when a
  call faults on it (WI ch. 1 and 2). Unlocking a discardable block makes it the last in line.
- **GlobalNotify** stores one function per task. KERNEL calls it before it discards a block of
  that task, with DS and ES equal to SS and in whatever task is running; 0 keeps the
  block. It is not called for moves (WI ch. 2).
- **LocalNotify** stores one function per local heap, at 1Eh of its description, and
  returns the old one. It is called with 0 (the heap is full: bytes needed, largest free
  block), 1 (a block moves) or 2 (a block is discarded); not 0 means yes, or that the
  heap grew. The default function only acts on 0: it enlarges the segment, up to 64 KB
  (WI ch. 2). It gets the heap's segment in DS and the description in DI, and OLE 2 uses
  DI (w16).

## What KERNEL calls in the other modules

| It calls | When |
|---|---|
| the function from SetTaskSignalProc | below |
| the functions from SetResourceHandler, which USER sets for cursors (type 1) and icons (type 3) of each program and library | when such a resource is loaded: (memory, instance, resource). The memory was already allocated in all 39 calls; the function fills it and returns it. |
| USER SignalProc.314 | a library is loaded before there is a task with a signal function |
| USER FinalUserInit.400 | once, when the first program starts |
| USER IsUserIdle.333, UserYield.332, GetFreeSystemResources.284 | idle, Yield, start of a program |
| DISPLAY UserRepaintDisable.500 | a program ends: with 1 before, with 0 after its memory is freed |
| KEYBOARD AnsiToOem, OemToAnsi, Inquire, EnableKbSysReq; SYSTEM InquireSystem, Get80x87SaveSize, CreateSystemTimer | file names; once at start; drive types |
| WEP(1) of SYSTEM, KEYBOARD, MOUSE, SOUND, COMM, GDI, USER, in this order, then Disable of MOUSE and KEYBOARD and DisableSystemTimers of SYSTEM | Windows ends: USER calls ExitKernel, which does not return |
| the function from FileCDR | a program changed files: next paragraph |

**FileCDR.** One function for the whole system; 0 removes it, and -1 returns it. The call
returns 1, or 0 if another task's function is there (UW 238). When a program ends, USER
removes a function that lies in it (WI ch. 3). KERNEL calls it in the running
task after DOS has succeeded, with AX as the program gave it and a far pointer to the full
path, which lies in KERNEL's own segment (seen once, for 3Ch, create). The operations are
39h, 3Ah, 3Ch, 41h, 43h, 56h (the old name), 5Ah, 5Bh and 6Ch. The book also names 57h;
w16 found that 3.1 does not call for 57h, nor for 4300h, which only reads the attributes.

**Signals.** Arguments in order: task or module, code, exit value, instance, queue.
The function returned 0 each time.

| Code | When | First argument | Others |
|---|---|---|---|
| 20h | a program ends | task | the program's exit value (the AX of INT 21h 4Ch), instance, queue |
| 40h | a library was loaded, before its own start | module | 0 |
| 80h | a library is unloaded | module | 0 |
| 666h | a program ends by a fault (UW 359; not seen here) | task | FFFFh, instance, queue |

The code is also in BX. 40h and 80h always go to USER's own SignalProc, even if the task has
set another function (UW 359).

**DoSignal** (KEYBOARD, Ctrl-Break) asks USER for the window with the focus and its task,
and calls the function at 26h of that task's database with 1 and 0; the usual one does
nothing (UW 234).

## What they do without KERNEL

Instructions that fault in ring 3, so neo3x serves them (docs/CPU.md):

- **USER:** `CLI` and `STI` some 1,850 times each in the session, too few to cost
  time. For each program it sets the vector of the divide error (INT 21h 2500h).
  One INT 31h 0300h.
- **GDI:** INT 21h 50h and 62h (set and get the PSP), INT 31h 0202h and 0203h
  (an exception handler) once each.
- **Programs and libraries:** many INT 21h functions directly, besides
  DOS3Call; INT 2Fh 1500h (CD-ROM drives) and INT 25h (absolute read) in File
  Manager.
- **Calculator:** INT 3Dh, some 400 times from 23 places: the `FWAIT` of the
  floating-point emulator. It stays an interrupt although the VM has a
  coprocessor. WIN87EM serves it: it sets the vectors 34h to 3Eh, and 75h.

## TOOLHELP

It works on KRNL386's inside: it puts its own function into 2Ah of every task
database, reads the segment tables of modules, and takes the global heap from
GlobalMasterHandle. The first two are layouts neo3x keeps; the heap is not. Of the
programs of Windows 3.1 only Dr. Watson and Object Packager use it, and neither is
part of phase 1. It is left out until something needs it, and is then rewritten.

## For M3

The books and w16 answer most of what the session left open. To check with test programs
that run on both kernels, before neo3x relies on it:

1. each error path above: programs that pass bad pointers and bad handles to USER and GDI,
   or fault. **First K327,** where the only full description is Wine's;
2. what a program gets back from an empty drive, with and without SetErrorMode(1);
3. the results of the yielding functions (OldYield gave FFFFh; USER saw 00FFh in AX after a
   wait), and the order of the tasks;
4. a full local heap, and discarded blocks with GlobalNotify;
5. FileCDR's operations.

A difference with the books to keep in mind: the pseudocode in WI is of the debug and
retail KRNL386 together, for Enhanced mode too; neo3x needs the retail one in Standard mode.

## Prior work

- **[w16](https://github.com/segin/w16)** (CC0, revision 7c128bb), a clean-room Windows
  3.1 for DOS, written with Claude. Its notes say that Windows 3.1 boots on its KERNEL
  with the original USER, GDI, drivers and Program Manager, with the same screen as on
  Microsoft's. So the plan of neo3x is known to work; we have not run it ourselves. Its
  `ARCHITECTURE.md` describes hundreds of tests of KERNEL functions against Windows 3.1.
  Where it covers what we measured (signals, task start, the local heap), it agrees.
  Its probes TK15 (scheduler), TK38 to TK41 (`__GP`, K327), TK64 (FileCDR), TK85 (faults)
  and US27 (bad pointers to USER) are the source of most *(w16)* marks above.
- **[osFree](https://github.com/osfree-project/WIN16)** (revision 86a31a4), a Windows 3.0
  clone at an early stage, with its own KERNEL, from HX-DOS, Wine and TWIN code.
- Wine and Sun's Wabi replaced all three modules. In Wine, SetTaskQueue is a stub, so
  Wine's KERNEL alone would not carry the original USER.
- Neo98 has its own 16-bit KERNEL, also with its own USER.

## Sources

- Wine, `include/task.h` (revision 77c3055), `dlls/krnl386.exe16/task.c`
  (88a0161, LGPL-2.1-or-later), `kernel16_private.h` and `krnl386.exe16.spec`
  (master): read for facts, no code copied.
- Wine, `dlls/krnl386.exe16/local.c` (9c896ab) and `kernel16_private.h`: the
  layouts of the local heap, the start of a data segment and the module table,
  read for facts; the probe found them the same in Windows 3.1 wherever it could
  see them used.
- w16, `ARCHITECTURE.md` and `docs/notes/krnl386-handover.md`: read for facts, no code
  copied. Its statements are checked in the reference VM before neo3x relies on them.
- Wine, `dlls/krnl386.exe16/error.c`: K327.
- Our own measurements of 2026-12-29: `tools/w31probe.py run`, Windows 3.1
  (3.10.103) in Standard mode, QEMU 11.1.1.
- *(UW)* Schulman, Maxey and Pietrek, *Undocumented Windows* (Addison-Wesley, 1992),
  chapter 5, KERNEL. The numbers are its pages.
- *(WI)* Matt Pietrek, *Windows Internals* (Addison-Wesley, 1993): chapters 1 (start),
  2 (memory), 3 (tasks and modules) and 6 (scheduler). Both books were read in scans at the
  Internet Archive, for facts; none of their code or pseudocode is copied.
