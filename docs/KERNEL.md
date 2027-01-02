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
reports from the original Windows 3.1. What has no mark we measured: in M2 by watching
USER and GDI, in M3 with test programs ("What KRNL386 answers, measured" below).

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

| Entry | Used by | Meaning (Wine's names) |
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
  28h the letters `LH`. The other fields: Wine's `local.c`; those we saw are under
  "What KRNL386 answers, measured".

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
command line begins), CX = lowest address the stack may use, DX = how to show the window, and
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
return something in:** a stub in C++ does so by itself.

**Some functions leave their result in a second register too, and USER and GDI take it from
there** (found in M5, program `results`). GDI tests CX with `JCXZ` after LocalAlloc, for example.

| Functions | Also |
|---|---|
| LocalInit, LocalAlloc, LocalReAlloc, LocalLock, LocalUnlock, LocalSize, LocalFlags; GlobalAlloc, GlobalReAlloc, GlobalFree, GlobalUnlock, GlobalFlags, GlobalDosAlloc, GlobalDosFree; GetExePtr, GetCodeInfo, GetModuleUsage, GetModuleFileName, FreeProcInstance, SizeofResource | CX = AX |
| GlobalLock, LockResource | CX = DX, the selector |
| GlobalFix, GlobalUnfix | the handle in AX, the selector in DX. GDI's stroked fonts and DIBs use DX |
| GetTaskDS | the instance in AX and DX. USER takes DX |
| GetExpWinVer | DX = 0. USER tests it |
| LoadModule | the new task in DX, 0 for a library or an error. MMSYSTEM uses it |
| GetCodeInfo | the module in ES, where USER takes it from; ES is kept if there is no code at the address |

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
  own K327 does return, and the display driver then faults), and with what we measured.
- **A fault in a program:** USER's SysErrorBox, below. KERNEL calls the task's signal function with
  666h, and ends the task (UW 360: with INT 21h 4CFFh; we measured FFFFh). The other tasks go on.
- **A division by zero** goes to the task's own INT 0 handler. The one USER sets shows
  "Divide By Zero or Overflow Error" and ends the task with 0 (WI ch. 3, w16).
- **A disk error** (no floppy in the drive): DOS calls INT 24h, and Windows shows a "System
  Error" box. Meanwhile the byte that GetLpErrMode points to is 1
  (UW 262), and the global heap is frozen (WI ch. 2). With SetErrorMode(1) there is no box and
  a default answer (WI ch. 3). What we measured: "Drives and their disks" below.
- **A missing library, FatalExit and FatalAppExit:** below.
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
- **Some programs never let Windows idle.** Write waits for input while it is empty. Once
  something is typed, it asks DOS for the time and calls PeekMessage without end: 8,010 times in
  3 seconds on the original, traced in the reference VM. On neo3x one core of the processor is
  busy then. That is the original's behaviour and stays so (decided by the user, 2026-12-30).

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

Measured (program `leaves`):

- **The signal function runs on the program's own stack**, where the program stopped. It may let others run, and one of them may end meanwhile:
  MMSYSTEM closes the music that a program left open, MCISEQ yields until it is quiet, and MMSYSTEM's helper MMTASK ends then. With one stack for all
  endings, the second overwrites the first one's return addresses.
- From there on GetNumTasks does not count the program, though IsTask still knows it. If no other is left, Windows ends at once, without that signal.
- After a fault, both signals (666h and 20h) come on a stack that is not the program's, and it is still counted.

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

### Boxes for errors

Measured with a stand-in for USER (programs `boxes` and `ignore`), and seen with the real one (`trouble`). KERNEL calls
SysErrorBox(text, title, left, middle, right): the buttons are 0 for none, 7 for Ignore and 8008h for Close, 8000h being the one that
Enter presses. The result is the place, 1 to 3. The real USER shows a box only for a program that has a queue for messages, and
returns at once for others.

| What happened | Title | Text | Buttons |
|---|---|---|---|
| a fault 12 or 13 whose instruction can be skipped | the module's name | "An error has occurred in your application." and what the buttons do | Close, Ignore |
| after that with Close, and for all other faults | Application Error | "NAME caused a General Protection Fault in module FILE at SSSS:OOOO. Choose close. NAME will close." | Close |
| FatalAppExit | Application Error | the program's text | Close |
| FatalExit | Application Error | "Application requested abnormal termination" | Close |
| a call of a function that its module does not have | Application Error | "Call to Undefined Dynalink" | Close |
| LoadLibrary of a file that is not there; a program or library that needs one | File Error | "Cannot find NAME.DLL", without the folder | Close |

- **neo3x adds one box:** a program that ends while it is starting has no queue yet, so USER answers 0 and shows nothing. The program
  that started it, mostly Program Manager, then shows "NAME ended while it was starting." and the text. The box takes three lines and
  does not wrap long ones: if the text itself has more than one, that sentence is the title. (Of a fault's text, "Choose close..." is never seen.)
- **While a module named DRWATSON is loaded, the first of these boxes, with "Ignore", does not come.** Dr. Watson shows one like it himself, before
  KERNEL hears of the fault. Any program with that name has this effect.
- SSSS is the number of the segment. Fault 12 is "a Stack Fault", 6 "an Illegal Instruction". The name for a segment that cannot be loaded, "a
  Segment Load Failure", comes from the books; it was not measured.
- WinExec of a program that is not there shows nothing: the caller does that.
- If a program needs several libraries that are not there, there is a box for each, in the order in which the file names them; those that a library
  needs come when it is its turn. One that two files need has two boxes. A library that is there but cannot be used is taken away before the next box
  (SignalProc 80h). The error is 2, as with one. neo3x also lists them all on the terminal, each once and with the first file that needs it.
- **SetErrorMode** counts for the task that calls it; a program does not get it from the one that starts it. 2 leaves out the second box
  of a fault, not the first. 8000h leaves out those for missing files. 1 changes nothing here.
- **Ignore** goes on behind the instruction, and nothing else: registers and stack stay as they were, also for POP. Only some
  instructions can be skipped (`src/cpu/instruction.cpp`): those with a mode byte that read or write memory, MOV with an offset, POP and MOV of a
  segment register, LDS and the like, XLAT, and a near CALL through memory. Not: string instructions, PUSH, far CALL, JMP, RET, IMUL with a
  constant, BOUND, the coprocessor's, and any with LOCK or REP.
- The original is fragile here: in about one of six sessions of `trouble` it falls back to DOS while a box closes. Then
  `tests/vmtest_setup.py` records it again.

### Refused arguments

K327 gets the error in BX and the value in CX:AX. The codes are those of LogParamError in the SDK's windows.h: 6040h for a
window handle, 6061h for a GDI object, 6062h for a device context, 7007h for a pointer. Bits 13 and 12: 2 for one word, where only AX
counts, 3 for two. neo3x writes to the standard error output which function refused what, and which program called it:

    neo3x: NOTEPAD called USER.SENDMESSAGE with a bad window handle, 1234h; the function did nothing

- The stack says who called: compiled code for Windows marks a far function's frame with bit 0 of the BP that it saves (`inc bp`, `push bp`), so
  the chain of callers can be followed. A far call into USER or GDI is recognised by the CALL instruction before the return address.
- While Windows ends, MMSYSTEM sends WM_CLOSE to a window that is already gone. That is not reported.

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
| 666h | a program ends by a fault (UW 359); 20h follows | task | FFFFh, instance, queue |

The code is also in BX. 40h and 80h always go to USER's own SignalProc, even if the task has
set another function (UW 359).

**DoSignal** (KEYBOARD, Ctrl-Break) asks USER for the window with the focus and its task,
and calls the function at 26h of that task's database with 1 and 0; the usual one does
nothing (UW 234).

## What they do without KERNEL

Instructions that fault in ring 3, so neo3x serves them (docs/CPU.md):

- **USER:** `CLI` and `STI` some 1,850 times each in the session, too few to cost
  time. For each program it sets the vector of the divide error (INT 21h 2500h).
  One INT 31h 0300h: INT 2Fh 160Bh in real mode, which asks for programs of DOS that stay in memory. The
  answer without any: no error, and ES:DI stays 0:0 (program `exceptn`).
- **GDI:** INT 21h 50h and 62h (set and get the PSP), INT 31h 0202h and 0203h
  (a function for divisions by zero) once each: "Functions for faults" below.
- **Programs and libraries:** many INT 21h functions directly, besides
  DOS3Call; INT 2Fh 1500h (CD-ROM drives) and INT 25h (absolute read) in File
  Manager. INT 25h and 26h leave the flags on the stack, 2 bytes that the program removes. neo3x
  answers "drive not ready" (carry, AX = 8002h).
- **Calculator:** INT 3Dh, some 400 times from 23 places: the `FWAIT` of the
  floating-point emulator. It stays an interrupt although the VM has a
  coprocessor. WIN87EM serves it: it sets the vectors 34h to 3Eh, and 75h.

## TOOLHELP

It works on KRNL386's inside: it puts its own function into 2Ah of every task
database, reads the segment tables of modules, and takes the global heap from
GlobalMasterHandle. The first two are layouts neo3x keeps; the heap is not. Of the
programs of Windows 3.1 only Dr. Watson and Object Packager use it. neo3x gets its
own in phase 2 (docs/PLAN.md).

What its 34 functions do is published: the SDK has the functions, the structures and the callbacks *(PR)*, and
chapter 10 of UW says where the original takes each value from. Nothing had to be disassembled.

- **Every structure** begins with its size, and another size gives 0; so does a null pointer. Only MemManInfo takes any size (program `toolsize`), and
  an image editor of 1993 relies on it: it never sets the size, and ends at once when it gets no answer.
- **A handle or a selector** will do in most places: GlobalHandleToSel only sets bit 0 (UW 626).
- **Notifications** (NotifyRegister) and **faults** (InterruptRegister): one function for each task, and task 0 is the current one. The
  first that was registered is asked first, and it can keep the event from the others. A function for faults runs as the task that made the
  fault (UW 627 to 634). What lies on its stack is in PR 2, page 536.
- **MemManInfo** is INT 31h 0500h, with the page size always 1000h. In Standard mode only the largest free block means anything (UW 630, PR 3).
- **StackTraceFirst** finds a waiting task's registers behind the SS:SP of its task database: BP at 10h, IP at 12h, CS at 14h (UW 635).

**What the original answers** (programs `lookups`, `blocks`, `insides`, `stacks`, `notices`, `catches` and `classes`), and neo3x's own
(`src/kernel/toolhelp*.cpp`, `notices.cpp`, `catchers.cpp`) too:

- ModuleFindName tells small letters from capitals. ModuleFindHandle wants the module's own handle, not that of an instance.
- For the running task, SS and SP are those of its last switch, or of its start.
- **A block that belongs to a program** has its task as the owner, not the PSP, and the flag 100h. The other flags are the high byte of
  GlobalFlags: 4 for the data segment, 8 for discardable code.
- A block that was thrown out, or a segment that was not needed yet, is not found.
- **The list of all blocks** ends with one of the type 9, where the heap ends; so does the list of the free ones. GlobalInfo counts one more
  than the list of all has, and one less than the list of the free ones.
- MemManInfo tells the numbers of INT 31h 0500h. TimerCount gives the same time twice in Standard mode.
- neo3x's list has its own blocks, at its own addresses, so only its rules are the same.
- **Notices** (NotifyRegister): 1 a segment was loaded, 2 one is freed, 3 a library starts, 4 a task starts, 5 it ends (with the exit code),
  6 a module goes, 8 and 9 a task gets its turn and gives it away, 0Bh a text of OutputDebugString, 0Ch and 0Dh LogError and LogParamError. Only 8
  and 9 have to be asked for, with the flag 1. A library: 1 for each segment that is loaded, in their order, then 3; at the end its WEP,
  then 6, and 2 for each segment and once more. A program that starts: 1 as the task that starts it, 9, then as the new one 8 and 4.
  GlobalFree of other memory is not told, and neither is FatalExit, for which the SDK has 7.
- **Faults** (InterruptRegister): 0, 1, 3, 6, 0Ch, 0Dh and 0Eh. The function runs in the program that made the fault, on its stack, with all its
  registers; AX comes from MakeProcInstance's thunk. A fault that a `__GP` table expects is not told. INT 3 of DebugBreak shows a place in KERNEL.
- **TerminateApp** ends a program at once, also one that waits. Its last notices and signals are those of a normal end, with FFh.
  Not measured: the text of its box without the flag 1 (neo3x shows one of its own), and whether K327 gives the notice 0Dh (neo3x's does not).
- **Local heaps:** LocalInfo gives 1 for any memory, with 0 blocks where there is no heap; it counts the last block, which only marks the
  end. The heap has the type 1 if it is USER's and 2 if it is GDI's. In GDI's a block has the type of its object, by the mark in it: 1 pen
  (4F47h), 2 brush, 3 font, 4 palette, 5 bitmap, 6 region, 7 device context. 0FFh is a free one, and all others are 0.
- **MemoryRead and MemoryWrite** take a handle or a selector, and stop at the segment's end; the result is how many bytes there were.
  They read and write code as well, and a block of more than 64 KB as a whole.
- **StackTraceNext** ends at a frame whose BP is 0 or not above the one before. An odd BP says that the call was a far one (flag 0). With an even one,
  it was far if there is a code selector in the place for CS, otherwise near (flag 1).
- **TaskSetCSIP** makes a waiting task go on elsewhere, with its stack as it was. A task that waits is somewhere in KERNEL on the original. On
  neo3x TaskGetCSIP and StackTraceFirst tell the place in the program where it goes on. For the running task they give 0. A task that does not
  exist ends the program on the original, and gives 0 on neo3x.
- A program may bring its own copy of the file: wherever a TOOLHELP.DLL is, neo3x's is loaded in its place.

**Window classes.** USER keeps them in a list in its own data segment. TOOLHELP gets the first with USER's
UserSeeUserDo.216 (5, 0, 0, 0), which UW and WI both describe; it returns the address in AX. Of the structure (UW 403, WI 302), ClassFirst and
ClassNext give 00h, the next one, 0 at the end; 04h, the name, as an atom of USER's; and 14h, the module that registered it. At 02h are the
letters `NK`. The newest class comes first. The program `classes` finds all of that on the original, and on neo3x, for each of the 14
classes that are there when a program is the shell.

## What KRNL386 answers, measured

The test programs in `tests/kernel` ran on the original in Standard mode and in Enhanced mode ("386 Enhanced mode" below); what each wrote is
in `tests/kernel/expected`, which neo3x has to repeat. Those files are the full record. This section
has what one needs to know to read them, and what the books have otherwise or not at all.

### The start of a program

- Registers: the table under "Starting modules". The stack is at least 1400h bytes. The rights of DS are
  F3h and of CS FBh (`LAR`).
- InitTask returns in CX the lowest address the stack may use, SP - stack size + 96h (a reserve for interrupts),
  and writes it to 0Ah of the data segment; 0Ch and 0Eh get SP. BX is behind the blanks and tabs of the command line: 85h for a line of four. If its
  length, at 80h, is 0, BX is 80h. Otherwise the first 0Dh becomes a 0, wherever it is, also behind another 0; the length is not used for that (program `tail`).
- The PSP begins with `CD 20`. 32h holds 14h (the number of file handles), 5Ch the words 2 and how to show the
  window, 6Ch `00 20 20 20`. The first handle a program gets is 5.
- The environment's selector has the limit FFFFh, and a setup program reads 512 bytes from each variable on. One that a program gives with LoadModule is
  copied up to its two zeros, and has only this size (program `tasks`).
- The environment has the strings, then the word 1, then the program's path. For the shell that path is
  KRNL386's.
- GetVersion gives 0A03h, GetWinFlags 0419h. `__0040H` is at 400h with the limit FFFFh.
- LoadModule copies 80h bytes of the command line as they are, and does not look at the length that they begin with (program `tail`): OLECLI
  has a blank there. WinExec leaves out one blank after the program's name, and adds .EXE.
- A new task has error mode 0, whatever its parent has.
- LoadModule and LoadLibrary give 2 for a file that is not there (also for a missing library of it), 3 for a
  directory that is not there, 5 for a program loaded as a library, 14h for a file that is not a program, and 0 if
  the library's start function gives 0.

### The task database

Also seen filled in: 14h 037Fh (the coprocessor's control word), 62h 80h and 64h the PSP (the disk
transfer area), 66h the drive + 80h and the directory with a 0, F2h the module's name.

### The module table

It begins as the NE header of the file does, with these changes: 2 word, how often it is used; 6 word, the next
module; 8 word, address of the entry of the data segment in the segment table (0: it has none).
The table of segments has ten bytes for each: the eight of the file, then the handle; an entry's flag 4 says that
the segment was loaded. 0Ah points to the load information, whose path begins at its byte 8. 28h lists the
modules it imports, by handle.

- Flags: 4000h is added for every library, 40h for a module with a data segment of its own (0342h for a program,
  C341h for a library, C300h for one without data).
- MORICONS.DLL has no segments, but its header says that it has a data segment. LoadLibrary gives a number that is not its
  module; GetModuleHandle gives the right one. neo3x gives the module both times.
- GetModuleHandle finds a module by its name, in any case, and by the file's name with or without a path. In DX it
  gives KERNEL's own.
- LoadLibrary looks for a loaded module by the file's name alone: `C:\NOWHERE\LIBTWO.DLL` gives the LIBTWO that is
  there.
- A library without a data segment has its module handle as its instance.
- GetProcAddress of a constant such as `__AHINCR` gives FFFFh:value.
- MakeProcInstance's thunks are 8 bytes apart (`B8`, the data segment, a far jump). A freed one is used again.
- GetCodeInfo fills 12 bytes: the segment's four words of the file, its handle, the shift of the file's sectors.

### The global heap

- Sizes are rounded up to 32 bytes; above 1 MB, to 4 KB, because a limit counts in pages from there.
- A segment of a module, other than the automatic data segment, gets 2 bytes more than it asks for before that: one of 1Fh bytes has 40h
  (program `folded`).
- What a program changes in the type of a block's own selector stays when the block moves or gets another size: Borland Pascal's window
  functions are data that PrestoChangoSelector made code in place (program `turned`). After SetSelectorLimit with less than the block has, the
  original stops inside GlobalCompact when it moves that block; neo3x moves it.
- The handle of a movable block is its selector minus 1. GMEM_FIXED in a program gives a movable handle all
  the same; in a library, a fixed one.
- The lock count (low byte of GlobalFlags) counts GlobalLock only for discardable blocks. GlobalFix, GlobalWire and
  GlobalPageLock count for all.
- A block of more than 64 KB has a selector for every 64 KB, 8 apart. Each reaches to the block's end.
  GlobalSize knows only the first.
- **A block keeps all its selectors while it is empty,** and so its handle when it gets its contents again. Only when it grows over another 64 KB
  does GlobalReAlloc give a new handle. A resource has the selectors for its size from LoadResource on, also if it is read later (program `large`).
- After GlobalFree of a resource, in place of FreeResource, the old handle stays in the module's table, and LoadResource gives it again.
- neo3x does not free the table of a module or a task for a program, which the original does (and Windows goes down then). It says so on the terminal.
- A discarded block keeps its selector, not present: rights 73h (code 7Bh), flags 4100h (code 4900h).
- GlobalReAlloc(h, 0, GMEM_MODIFY | GMEM_SHARE) makes the module that calls it the owner. USER does that with what a program puts on
  the clipboard, so that it stays when the program ends (program `blocks`).
- GlobalReAlloc(h, 0, GMEM_MOVEABLE), which is GlobalDiscard, gives 0 if the block is locked, not discardable,
  or its owner's function answers 0.
- GlobalCompact(-1) throws out all discardable data, and in Enhanced mode all discardable code too (program `mem386`). In Standard mode the code
  that was called last stays, because it has a part of the memory for itself. neo3x keeps all code then: a difference that stays.
- A block has at most 16 MB less 64 KB, also where there is more memory; GlobalCompact tells no more either.
- 112 MB are refused; so is every size there is no memory for, after throwing out what can go.

### The local heap

- The four last fields of the description in "The local heap" above: 14h handle table, 16h free handle, 18h handles
  in a new table (20h), 1Eh the notify function. A free entry has FFFFh in its second word and the next
  free one in its first.
- LocalInit(segment, 0, n) puts the heap at the end of the segment, from its last byte less n on, rounded up to a
  multiple of 4. It never begins below 0Ch, whatever n or the given start: KERNEL's own words are there. MMSYSTEM
  makes such heaps, of 80h bytes with n = 7Fh, for its list of devices (Media Player needs it). n = the segment's
  whole size makes KRNL386 fault.
- Fixed blocks are put at the lowest place, movable ones at the highest.
- LocalSize gives the size in CX too. LocalReAlloc with a fixed block that has to move needs LMEM_MOVEABLE.
- A full heap grows, but only if the request fits into 64 KB; otherwise the segment stays as it is.
- LocalShrink moves the last movable blocks down into free ones.
- neo3x writes into a heap only through links that agree on both sides: a block's neighbours, a free block's place in the
  list, a handle and its block. When a program has written over them, KERNEL stops there and says so, once for each heap.
  The atom table is checked in the same way. KRNL386 was not asked what it does then.
- GetHeapSpaces gives in AX the free space and in DX the whole, both of what the heap could become, not of what it is.

### Tasks

- OldYield, Yield and DirectedYield give FFFFh when another task ran. WaitEvent gives 0 if it did not wait, and 00FFh
  if it did. The order of the tasks is as WI has it, "Which task runs next" above.
- SetPriority gives the new priority, not the old one.
- At a program's end, its libraries' WEP gets 0. ExitKernel calls no task's signal function; it calls WEP(1) of all
  libraries, in the order of the module list.

### Faults

- **`__GP`:** as described above under "When something goes wrong". The error code is 0, or the bad selector without its two
  low bits, also for a block that was thrown out. HasGPHandler finds an address from the row's first offset up to, but
  not including, its end.
- **K327 without bit 15:** SP = BP + 2, BP = [BP] without its bit 0, which marks the frame of a far call, AX = CX = DX = ES = 0, SI and DI kept; it goes on at
  the offset [BP-2] in the segment that called K327. So Wine is right, and not w16's K327, which returns.
- **A program that faults** (measured with SetErrorMode(2), which leaves the box out): its signal function gets 666h, then
  the usual 20h; the exit value is FFFFh both times. UW has 4CFFh.
- LogError and LogParamError return without a trace; AX is kept.

### Thunks of MakeProcInstance

A thunk is 8 bytes that belong to no module: `MOV AX, data segment` and `JMP FAR function`. GetCodeInfo and GetCodeHandle
look through it, but only at the address where it starts, and answer for the function. GetExePtr of its selector is 0. USER's
SetWindowsHook needs that to find the module of a hook (program `modules`).

### Whose memory it is

GetExePtr, GetModuleHandle (with a handle in place of a name), GetModuleUsage, GetExpWinVer and GetModuleFileName take any handle or
selector, and agree about whose it is (program `owners`):

- Memory that a program allocates is the program's: fixed, moveable, shared, with its selector turned into one for code, and also when a library
  allocates it for the program.
- The task database, the program segment prefix, the environment, the queue, the thunks, further selectors for a segment (AllocSelector,
  AllocDStoCSAlias), blocks without bytes and freed ones are nobody's: 0.

USER depends on it. Whenever a program ends, it looks at the procedure of every window whose program is for Windows 3.0 or later, asks
GetCodeInfo and then GetExePtr whose it is, and where the answer is 0 it puts DefWindowProc in its place. When a library goes, the same happens to
the procedures in that library. Programs in Borland's Pascal make the procedures of their windows in memory of their own: with 0 for that
memory, their windows are dead as soon as any other program ends, such as MMTASK, which ends after music was closed (program `classes`).

### Segments in short form

The flag 8 of a segment ("iterated") says that it is stored as records: how often, how many bytes, and the bytes. Its relocations count from
the beginning of the unfolded segment (program `folded`). Linkers use it for data. Code stored so makes the original fault.

### The beginning of exported functions

An exported function begins with `PUSH DS`, `POP AX`, `NOP` or with `MOV AX, DS`, `NOP`. When its segment is loaded, KERNEL puts there what
its export's flags ask for (program `exported`):

- 2, the module's own data segment: `MOV AX, number`, in libraries and in programs, also without 1.
- 1 alone: three `NOP` in a program, where AX comes from MakeProcInstance's thunk; `MOV AX, DS` in a library.
- PatchCodeHandle.110 does it again for one segment. Functions that are not exported stay as they are.

### Programs that load themselves

The flag 0800h of the NE header says that a program has a loader of its own in its first segment, mostly because the others are compressed.
PR 1, chapter 24 describes it. What the original does (program `selves`), and neo3x too (`src/kernel/own_loader.cpp`):

- The segment begins with `A0`. KERNEL loads it, and writes the addresses of its MyAlloc, EntryAddrProc and SetOwner (which is the export 403)
  to 10h, 14h and 24h. Then it calls BootApp with the module and the opened file, on the stack of the program that started this one.
- **BootApp's result counts,** although PR says that it has none: below 32 it is the error that WinExec returns. (The original then leaves the
  module behind; neo3x removes it.)
- KERNEL gives memory to no other segment. In the module's table it takes the ring (0C00h) out of the flags of all segments, and adds 4000h to
  those of code.
- **MyAlloc** returns the selector in AX and the handle in DX; PR has them the other way round. For the size 0 there is only a handle.
  It and EntryAddrProc leave DX in CX too, and there are loaders that take a CX of 0 for a failure.
- **LoadAppSeg** is called for each segment that is touched but not in memory, also after it was thrown out, and for the data segment of each
  further instance, which has its memory then. The first call has -1 in place of the file. If it returns 0, as many loaders do, KERNEL opens
  the file and calls again.
- The first segment stays as the loader left it: some unpack themselves there.
- **ExitProc is never called,** neither at the end of an instance nor of the last one.

### DebugBreak

The function for INT 3 finds IP, CS and flags of a place in KERNEL on its stack, and behind them the address DebugBreak returns to, after
its call (program `small`). neo3x does the same, so that a debugger finds the caller.

### Resources that come with the module

A resource marked PRELOAD is read when its module is loaded. Only the first LoadResource then calls the function from
SetResourceHandler, with that memory, whatever the type; later ones do not. USER's functions make pointers and icons fit the screen at that
time (program `handler`).

### Names of resources in a table of their own

The resource compiler of Windows 3.0 gave a number to each resource with a name, and wrote the names into a resource of type 15
(RT_NAMETABLE). FindResource looks there first, before the names in the file's own table *(tested, `named`)*. Its entries are: the length
(a word; 0 ends the table), the number of the type, the number of the resource, the name of the type and the name of the resource, both with a
zero behind them and in any case; the name of the type is empty if it has none.

- An entry fits if the names are the same, and for a type that is asked for by its number, if that is the entry's number as it is written: 000Ah
  fits RCDATA, 800Ah does not.
- The resource is then looked for by the entry's numbers, and only by those with bit 15 set. If there is none, the answer is 0.
- Asked for by its number, a resource is not looked for in the table.

GDI asks for `FONTDIR` in every .FON file. Those made for Windows 3.0 only have it in such a table.

### The start and the end of a program

- InitTask fills in the first 16 bytes of the data segment: what a program has there is lost.
- It leaves a word of 0 on the stack, and BP pointing there: the last frame of a stack trace (program `start`).
- **When a module goes,** with FreeLibrary or at a program's end, so do the modules that only it still used (program `layers`). First the WEPs of all
  those run, the module that was loaded last first; each still finds the others, and can call them. Then they are removed, in the same order.
  Only then comes the WEP of the module itself: what it used is gone, and a call of that fails. Meanwhile its own count is 8000h.
- A program's own module is the last too: the WEPs of its libraries run while it is still the running task.
- A mistake in a WEP ends only the WEP, without a box. neo3x tells it on the terminal.
- A WEP that returns without removing its argument is accepted. Paintbrush's PBRUSH.DLL has such a one (library `LIBTWO` of
  the program `modules`).

### Functions for faults

INT 31h 0202h (BL: the number of the fault) gives in CX:DX the function that is called for it, and 0203h sets one.
GDI sets one for divisions by zero when it starts. Program `exceptn`:

- Numbers above 1Fh are refused, with the carry flag.
- The function is called on a stack that is not the program's, with all other registers as at the fault. On that stack
  lie: a far return address, the error code, and the IP, CS, flags, SP and SS of the program. It returns with `RETF` and the
  error code still there; the program goes on with what is in those words then, so changing IP skips the instruction.
- A function that does not want the fault jumps to the one that was there before, with its stack untouched. The last one is
  KERNEL's: a division by zero then goes to the task's INT 0, and anything else ends the task.

neo3x calls such a function before it looks at `__GP`.

### INT 31h, the DPMI host

Programs call it themselves, most often for selectors (0000h to 000Ch) and memory (0500h to 0503h). `src/kernel/dpmi.cpp` answers as the
original does in Standard mode (program `dpmi`):

- 0400h gives version 0.90 and the flags 000Ah; AX stays as it was when a call fails.
- 0500h knows four numbers: the largest block in bytes, free pages twice, and 0 for the swap file. The others are FFFFFFFFh.
- 0501h gives the block's selector twice as its handle. 0600h and 0601h do nothing; 0604h gives 1000h.
- 0900h to 0902h all say that interrupts are on, and leave them on.
- 0009h also sets the unit of the limit: without its bit 15, a limit of 2 MB becomes 1FFh.
- 0204h and 0205h are the vectors of INT 21h 35h and 25h. INT 2Fh 1686h gives 0: protected mode.

**Where neo3x differs:**

- The original's DOS extender crashes when it is asked for a function that it does not know, also 0B11h; its 0503h (another size) and 0000h
  for no selector do not return. neo3x gives an error, and 0503h works.
- The original accepts any descriptor. neo3x accepts only ring 3 and nothing of the system, and **a segment ends where the guest's memory
  ends**: who asks for 4 GB from address 0 on gets 64 MB. Linux marks every segment as used, so bit 0 of the rights is always 1.
- **Interrupts in real mode** (0300h): there is no real mode, so neo3x answers itself, for INT 2Fh, the functions of DOS that take no pointer
  (19h, 2Ah, 2Ch, 30h, 36h) and the BIOS and the mouse, where nobody is. For others, and for 0301h to 0304h, it gives an error and says so.
  0201h only remembers what was set.

### Coprocessor fixups

An operating-system fixup of type 5 turns `9B` into `90`; type 6 turns `90 9B` into `CD 3D`, which is the emulator's `FWAIT`.
KERNEL serves INT 3Dh until WIN87EM sets it.

### Errors of the coprocessor

On a PC they are no fault (exception 16) but an interrupt of the hardware, which programs find at INT 75h. WIN87EM.DLL has its function there and
needs it: it leaves two errors on in the coprocessor, "invalid operation" and "denormal", also when the program has turned all off (control word
137Ch for 133Fh, program `numbers`). With the first it makes the coprocessor's stack longer than 8 numbers: the oldest go into memory. An error
that the program has turned off is cleared, and nothing else happens. Without this, a program that rounds a number that is too large ends with a
fault, although it wanted none.

- neo3x calls the function at INT 75h, if there is one, when Linux reports the error. Writing to the ports F0h, A0h and 20h, with which such a
  function ends the interrupt, does nothing.
- WIN87EM reads the failed instruction and repeats a copy of it, both through the addresses that the coprocessor gives. Processors since about
  2013 give only the offsets, and 0 for the segments. neo3x finds the segment by comparing the instruction there with the bits that the
  coprocessor keeps of it, in the code that runs and in what called it, and gives it to WIN87EM when that uses the selector 0.
- **A difference that stays:** a PC interrupts right after the failed instruction, Linux before the next one for the coprocessor. If the program
  has changed the number in memory in between, WIN87EM repeats the instruction with the new one.
- The reference VM cannot show any of this under KVM, whose processor gives exception 16 and ends the program. `w31run.run(accel="tcg")` has a
  processor made by QEMU that does it right for the first error; it does not know that the coprocessor's stack can be full.

### Ports of the hardware

In Standard mode a program can use them. neo3x has those that programs of Windows were seen to use (`src/kernel/ports.cpp`): the PC's clock chip (70h
and 71h), which tells how much memory there is, as Windows Setup, MSD and a browser ask it (program `ports`), and the ones that end an
interrupt. Any other port is a fault of the program. Other registers of the clock chip give 0, and the terminal says so.

### Where a program's stack begins

At the address that the header of its file has at 18h, in the segment that 1Ah names; if the address is 0, above its data and the room for the
stack (programs `stacked`, `apart`). An odd address stays odd. The segment can be another one than that of the data. KERNEL looks there only
when the program starts: the loader of a program that loads itself can write it there, and some have to, because they make the size of the data
in the table larger first (program `selves`).

### Strings and atoms

- lstrcmp and lstrcmpi compare in lower case. AnsiUpper of FFh gives 9Fh, which is a mistake of 3.1's own.
- An atom is C000h plus a quarter of the address of its entry. A table has 37 lists unless InitAtomTable was given
  another number.
- With too little room, GetModuleFileName gives the length of what it wrote, and GetWindowsDirectory the room it
  needs.
- A bad pointer gives 0: KERNEL has a `__GP` table of its own.

### Files

- INT 21h 60h (the full path) does not work: always error 2, and nothing is written. So it is in Enhanced mode, and in Standard mode on FreeDOS;
  there it works on MS-DOS 7.1.
- INT 21h 1Bh and 1Ch tell how a disk is divided, as 36h does, and the address of a byte for its kind (program `diskkind`). They leave the carry flag
  alone.
- PATH is searched too, after Windows' folders and the program's own, for libraries and by OpenFile. neo3x reads the lines with PATH and SET in
  C:\AUTOEXEC.BAT (`src/kernel/environment.cpp`): setup programs add their folders there. All else in that file is for DOS, which does not start in neo3x, and has no
  effect, SHARE included (decided by the user, 2027-01-01).
- INT 21h 34h gives the address of a byte that says whether DOS is at work, for functions that interrupt a program (program `dosbusy`). In neo3x
  it is always 0. The function leaves the carry flag alone.
- Reading needs room only for what the file has. Programs ask for 8 KB with a block that just fits a small file (program `reads`).
- A function that DOS does not have (6Bh, and all after 6Ch) is no error: AL is 0, and the carry flag stays as it was. 71h, for the long names of Windows
  95, gives 7100h with the carry flag, and programs then use the old functions (program `notdos`, also on MS-DOS 7.1;
  6.22 leaves the flag as the program had it, which sets it before it asks).
- FileCDR's function gets the path as drive, directory and the name as the program gave it (`C:\FTEST\watched.txt`), in its
  own case. It is called only after success (39h, 3Ah, 3Ch, 41h, 4301h, 56h were seen), and not when a private
  .INI file that exists is written.
- OpenFile with OF_PARSE gives 0. _lclose, _lread and the others give FFFFh for an error.

### Settings

- A section pointer of 0 gives 0 and an empty result, whatever the default. (A section that the file does not
  have gives the default, as documented.)
- A bad pointer (section, default or file) gives 0 and an empty result, also if the key exists. A default of 0
  gives the value if there is one, and otherwise 0 and an untouched buffer.
- Writing with a bad or no file name gives 0.
- **Not copied:** 3.1 cuts the blanks behind a value out of its own copy of the file when it is read, so
  that a later write changes that line too; and it ends the program when WritePrivateProfileString gets a section of 0.
  neo3x gives 0.
- **Windows never waits for the disk here.** With a busy disk, Linux held up single calls for 5 to 40 s *(measured on ext4: opening
  a file and emptying it, setting its size)*. So neo3x writes a file only when its text changes, and in a thread of its own
  (`src/dos/late_writer.h`). A program that opens or lists the file before that waits, and neo3x ends only when all is written. What
  programs write themselves, such as documents, is written at once and may wait.
- When a program itself writes, makes, removes or renames the file, the next use reads it again *(tested, also for WIN.INI)*.
- 3.1 keeps a copy of the file it used last, and reads the file again when its time is another than the one it
  remembers. If the clock goes on to the next two seconds while it writes, that happens without any other change. Blanks before a
  value, which it wrote itself, are gone then: a test must not depend on them.

### DOS, as the programs of Windows use it

Programs `drive` and `files`. The reference VM's DOS is FreeDOS.

- **What is left in AX after success counts.** 47h (current directory) leaves 0100h: Write looks for the end of the path with
  AL = 0, and says "Not enough memory" otherwise. 4Eh and 4Fh leave 0, and 4400h the same as in DX.
- **11h and 12h with an extended FCB** (FFh, attribute 8) find the label of the disk, which File Manager shows. The result at the
  DTA: FFh, five zeros, 08h, the drive, and the 32 bytes of the directory entry. AL = FFh if there is none.
- **440Dh with CX = 0860h** gives the parameters of the disk: type 5, attributes 1, sectors of 512 bytes, 2 FATs, medium F8h. A
  drive that is not there: error 0Fh.
- **32h** gives the drive's parameter block in DS:BX, through a selector. COMMDLG reads the number of FATs in it (at 8): 1 would
  be a RAM disk, and without an answer the icon of the drive is black. 1Fh, the same for the current drive, gives a segment of real
  mode in DS on the original, which no program can use; neo3x does not have it.
- **2Bh and 2Dh** set the clock, for Control Panel, and AL says if the time exists. 2Dh sets the BIOS's ticks too. Files get the
  time of this clock. neo3x remembers the distance to the host's clock, which it never changes, until it ends.
- **6601h and 5F02h**, for Windows Setup: the code page is 437, in BX and DX, and 6602h cannot change it (error 2, as without the
  file COUNTRY.SYS). 5F02h (drives of a network) gives error 1, as there is none.
- DOS counts the time in ticks of 55 ms, so it can give a second that is just over.
- The time comes from the BIOS's ticks: a program that writes to 0040:006C changes what 2Ch answers *(tested, `drive`)*.
  Otherwise neo3x takes it from the host's clock, which does not lose time when ticks are lost because the host is busy.
- Known differences that no program of phase 1 asks for: 4406h and 4407h at the end of an empty file (original: 0), AX after 4409h
  (0300h), 440Ah (0) and 4301h (= CX), 33h with an unknown AL (AL = FFh), the number of drives after 0Eh (5; neo3x: 26), and 1Bh, 1Ch, 37h,
  38h, 58h, 5D06h, 65h.

### SHARE: files that are open twice

Programs with OLE 2 want somebody who watches over files that are open twice, and some do not start without: a word processor says "You must exit Windows and load
SHARE.EXE". Microsoft had two: SHARE.EXE, a program of MS-DOS, and VSHARE.386, a driver for Enhanced mode, which came with Windows for Workgroups and with programs.

**In neo3x** what the driver does is part of DOS (`src/dos/sharing.cpp`): always there in Enhanced mode, never in Standard mode (decided by the user, 2027-01-01). What
setup programs add changes nothing: a line with SHARE in C:\AUTOEXEC.BAT or C:\CONFIG.SYS, or `device=vshare.386` in SYSTEM.INI. C:\DOS\SHARE.EXE, which they look for,
is a small program of neo3x's own that does nothing. So programs that want SHARE, and games that SHARE.EXE would stop, run on the same machine.

Measured with the VSHARE.386 (14,933 bytes, 1994-01-11) that comes with an image editor of the time, with SHARE.EXE of MS-DOS 6.22, with both, and with none (program
`shares`; `expected/shares.driver.txt` is from the first, `shares.386.txt` from the last). The driver starts Windows 3.1 only with SHARE.EXE or with one more line in
CONFIG.SYS, such as FCBS=16,8; otherwise Windows stays at its logo. The version for Windows for Workgroups does not start in 3.1. With both it is as with the driver alone.

With VSHARE.386, and in neo3x:

- **Opening:** bits 4 to 6 of the mode say what nobody else may do: 1 anything, 2 write, 3 read, 4 nothing is denied. Two opens go together if
  neither denies what the other wants, no matter whether they are of the same program. 0, as before DOS 3, goes together with 0; with the others it only keeps
  writers away, but it does not go together with 3. 5 to 7 are error 0Ch.
- **Refused:** error 5, and 59h says 20h, class 0Ah (locked), action 2 (try later). So it is for renaming a file that is open, creating it again and changing its
  attributes, in whatever way it is open. Deleting it is error 5 too, but 59h says 5. Nobody is ever asked.
- **Locks** (5Ch) belong to one open of the file. Another one that reads or writes a byte of them gets error 5 (59h: 21h), and its place stays. Setting
  a lock over another one, also an own one, is error 21h. They are taken away only as they were set, or when the file is closed.
- KERNEL does not keep the files of programs and libraries open: any mode works for them.
- INT 2Fh 1000h says in Enhanced mode that SHARE is there, even without the driver.
- The files of a CD are not watched over.

What SHARE.EXE does differently, which neo3x does not have: 0 goes together only with 0, unless the file is read-only; deleting gives error 2; and the box "Sharing
violation on drive C.", with Cancel and Retry, comes if a program does not say how it shares a file. A game that opens its own data twice, once in the old way, was tried on
the original: it runs with the driver and with none. With SHARE.EXE it stops, and asks to be installed again, because its file "must have the READ ONLY attribute".

A setup program tries whether locks work, but that is not enough for it: it also wants `device=vshare.386` in SYSTEM.INI, or else looks for SHARE in C:\CONFIG.SYS and
C:\AUTOEXEC.BAT and for SHARE.EXE in the folders of PATH, which it then adds to C:\AUTOEXEC.BAT. Without the file it gives up. So a machine needs the dummy.
The reference VM has no SHARE. FreeDOS, in Standard mode, takes modes that there are not (52h), which MS-DOS and neo3x refuse.

### Drives and their disks

Programs `floppies` and `cds`, sessions `nodisk` and `diskbar`. The reference is the original on **MS-DOS** 7.1 with MSCDEX 2.25, both from a boot
disk of Windows 98: `tools/w31run.py --dos` starts Windows 3.1 on it. FreeDOS gives the same for floppies, but for one
detail (440Dh with an empty drive), and gets on badly with MSCDEX.

- **The kinds of drives:** GetDriveType gives 2 for a floppy drive, 3 for a hard disk, 4 for a CD-ROM drive, which it takes for one of a network, and
  0 for none. A PC with one floppy drive also has B: in DOS; for KERNEL it is not there, and in neo3x neither.
- **An empty drive:** the box "Cannot read from drive A.", titled "System Error", with Cancel (which Enter and Esc press) and Retry. Retry does the
  same thing again. After Cancel, and with SetErrorMode(1) at once, the program gets: error 3 for all that takes a name, 0Fh for the current directory
  (47h), 5 for reading a file and for 440Dh, AL = FFh from 11h and 32h, AX = FFFFh from 36h. INT 25h gives 8002h, INT 13h the error 80h.
- **An empty CD-ROM drive** has the same box, and other errors: 5 for all that takes a name, but 12h for 4Eh and 3 for 3Bh. 47h works.
- **A write-protected disk:** the box "Write-protected disk in drive A.", and error 5 after Cancel. Opening a file for writing works. MS-DOS keeps what
  is written and fails when the file is closed; neo3x refuses the writing itself.
- **59h afterwards:** 13h with class 0Bh for a protected disk, 15h with class 5 for an empty drive, both with action 7: the user can help. (QEMU's drive
  says 1Fh, "general failure", for an empty one, so 15h is from Microsoft's MS-DOS 4.0, `MS_TABLE.ASM`, which is under the MIT license.) That is why
  File Manager in the reference VM offers to format the missing disk; with neo3x it says "There is no disk in drive A."
- **OpenFile** with OF_PROMPT and a file that is not there shows "Cannot find NAME", titled "File Error", with Close. Its second byte is 1 for a file on
  a hard disk or a CD.
- **Another disk:** DOS believes for two seconds after an access that the disk is still the same. neo3x sees the new one at once. The current directory
  of a drive is the root if the new disk has no such one.
- **Current directories:** each drive has its own. KERNEL gives each task its own only for the task's current drive; the others are shared by all.
- **Labels** longer than 8 letters have a point after the eighth in 4Eh, not in 11h.
- **A CD** (MSCDEX): files have the attribute 1, folders the size of their sectors, the label 9. The label is only found with CX = 8. The disk has always
  7FFFh clusters of two sectors with 2,048 bytes, none of them free. 3D01h gives error 5; 3D02h works, but not writing. A folder that is not there gives
  error 2 when a file is opened. 4408h, 440Dh and 440Eh give error 1, 4409h DX = 1000h, 440Ah 8000h more than 4400h.
- **A read-only folder** is only marked: everybody can write into it. neo3x keeps the mark in the extended attribute `user.DOSATTRIB`, not in the host's
  permissions.

In neo3x, a drive is a folder of the host (`src/dos/host_folder.h`), the image of a floppy (`floppy_image.h`) or of a CD (`cd_image.h`), and
`src/dos/files.h` has them all under their letters. Floppies are written, CDs never are (below). A file that a program has open stays
readable when its disk is changed; on the original the program gets an error, or data of the wrong disk.

### Writing to floppies

Programs `writes` and `tracks`, session `diskwork`. The reference is the original in Enhanced mode on MS-DOS 6.22.

- **In neo3x** what a program writes is in the image or folder of the host at once. If the host does not allow that (the file is read-only), the disk is
  write-protected. An image whose end is missing reads as zeros there, and gets its end back once something is written to it.
- **A full disk:** a write that does not fit as a whole writes nothing: AX = 0 without an error, and no cluster is used. A folder that cannot be made, or a
  file when the root folder is full, is error 5. Only the root folder can be full, all others grow.
- **The size in a folder** changes on DOS only when the file is closed; neo3x has it at once. No known program minds.
- **Errors of MS-DOS that one would not expect,** also on a hard disk: creating a file with * or ? in its name is 2; deleting a folder with 41h is 2; removing a
  file with 3Ah is 5. Folders get another name with 56h, but not another place (5).
- **The label** is an entry of the root folder. 3Ch with attribute 8 makes one, if there is none (else error 5), and it gets the archive mark. 13h and 17h with an
  extended FCB delete it and give it another name, which is how File Manager does it; 16h makes none (AL = FFh).
- **440Dh** for tracks: 0840h sets how a track is divided, 0842h formats one (with 1 in the first byte it only says whether that is possible: always), 0841h and
  0861h write and read one, 0862h verifies one; a track or side that is not there is error 5. 0867h works and changes nothing, and 0868h (the kind of the disk) is always error
  5 for a program of Windows. 0846h and 0866h (the number of a disk) work on the original, but give a program of Windows no data; neo3x does not have them.
  In neo3x a disk can only be formatted as large as its image is.
- **INT 13h** 03h and 05h write and format, as 440Dh does. Vector 1Eh is the address of the BIOS's table for floppy drives, 11 bytes, which File Manager changes
  while it formats. A PC without the functions 17h and 18h, as the reference VM, answers 1, and so does neo3x.
- **53h** makes the block of a drive (32h) from the parameters in a first sector, and File Manager writes into the block that 32h gives.
- **INT 25h for C:** File Manager copies the first sector of C: to a disk that it formats. A disk with more than 65,535 sectors is only read with a packet (CX = FFFFh),
  else the error is 0207h. In neo3x C: is a folder, and has only this one sector, of neo3x's own: it says that the disk cannot start a PC.
- File Manager does not format the drive that the PC started from. The reference PC starts from A:, so the session tells DOS that it was C:.
- **LongPtrAdd** and SetSelectorBase only move where the segment begins: its end may be behind all memory (program `strings`). File Manager goes through a block
  of 1.4 MB like that when it copies a disk. neo3x then makes the segment shorter, because Linux must not see what is behind the guest's memory.

### Windows starts again

ExitWindows(42h) and (43h) end in ExitKernel with the same number: WIN.COM starts Windows again, or the PC (programs `restarts`, `again`). neo3x builds a
new Windows in the same process, with the same window, sound and drives (`Session` in `src/host/main.cpp`), for both.

**ExitWindowsExec** runs a program of DOS in between. USER asks INT 2Fh, function 4B20h, for a block of 256 bytes below 1 MB (AX = 0; its segment of real mode in
DX, the offset in CX), writes the program's path there, and at 80h its parameters as DOS has them: the length, the text, 0Dh. Then ExitKernel gets 44h.

Microsoft's setup toolkit uses this to replace files that Windows uses. It writes `_MSSETUP.BAT` into the program's folder, and has its own small program
run, `_MSRSTRT.EXE`. neo3x runs no programs of DOS yet, but does what this one does (`src/dos/setup_batch.cpp`). It was measured with a batch file of all kinds of
commands, not read:

- It knows three commands, in any case: `DEL path`, `RMDIR path`, and `REN path name`, which replaces a file with the new name. DEL and REN also
  work with read-only files. A folder with files in it stays.
- At any other command it stops.
- Last it deletes the batch file and itself.

### Pointers to segments that are not in memory

Every function that gets a far pointer loads the segment it points into if that is not in memory, also when the offset
is behind its end. Functions that only get a handle (GlobalHandle, GlobalSize) do not. USER's RegisterClass
gives KERNEL such pointers into the resources and code of the program. GlobalHandle of a block that was thrown out gives in AX
what it was called with, of one in memory its handle.

### Libraries of programs for Windows 2

A program or library for Windows before 3.0 (the version in its header) gets a library as NAME.EXE, also if there is a NAME.DLL, and never as
NAME.DLL. Newer ones get only NAME.DLL. The original also warns the user of such a program, and once more for each of its libraries
("Application Compatibility Warning", a dialog box in KRNL386's resources); neo3x does not. Many of them write into their own code, which is a
fault in protected mode, on the original too.

### The usage count of a library that goes

In its WEP, GetModuleUsage gives 0. For USER's SignalProc(80h), which comes after it, it is 1 again, and USER deletes the
window classes of the library only then: with 0 they stay, and the library cannot start a second time (OLESVR.DLL, so
Paintbrush). When a program ends that still holds the library, the count in the WEP is 1 (programs `modules` and `boot`).

### Entries that hardly do anything

All keep BX, CX and DX unless the table says so.

| Entries | Bytes of arguments | Result |
|---|---|---|
| EnableDos.41, DisableDos.42, EnableKernel.124, ValidateCodeSegments.100, ValidateFreeSpaces.200, BUNNY_351 | 0 | all registers kept |
| A20Proc.165; FlushCachedFileHandle.319 | 2 | all kept |
| DiagOutput.340; ReplaceInst.201 | 4; 6 | all kept |
| GetLastDiskChange.98, DiagQuery.339 | 0 | AX = 0 |
| IsSharedSelector.345, IsWinOldApTask.158; SetWinDebugInfo.356; IsRomModule.323, IsRomFile.326, GetWinDebugInfo.355 | 2; 4; 6 | AX = 0 |
| MemoryFreed.126, GetAppCompatFlags.354; LimitEmsPages.156 | 2; 4 | DX:AX = 0 |
| GetFreeMemInfo.316 | 0 | DX:AX = -1 |
| GetCurPID.157, which SHELL calls with 5 and 0 | 4 | DX:AX = 0 |
| SetSwapAreaSize.106 | 2 | DX:AX = the request |
| SwapRecording.204 | 2 | AX = the request |
| NetBIOSCall.103, which is INT 5Ch | 0 | all kept, without a network |
| DebugBreak.203, which is INT 3 | 0 | all kept; without a function for INT 3 nothing happens |
| GetLpErrMode.99 | 0 | the address of a byte that is 0 |
| SetSigHandler.140 | 16 | 0; sets 24h and 26h of the task database, and gives the old ones; a handler of 0 puts KERNEL's back |

## 386 Enhanced mode

On the original, `WIN /3` puts WIN386 below Windows: virtual memory with a swap file, a virtual machine for each DOS program, and virtual device
drivers (VxDs) in ring 0. In neo3x, Linux has that place. What is left is what a program can see, and that is little: of the 56 test programs that
run in both modes, 10 give other results, in some 30 lines besides those of `whatmode`. All sessions with Windows' own programs look the
same, but for an icon in Control Panel.

**How it was measured:** the same programs on the original with `WIN /3` (`tools/w31run.py --enhanced`, docs/DEVTOOLS.md). Files `NAME.386.txt` in
`tests/kernel/expected` have the results where they differ from Standard mode.

| | Standard mode | Enhanced mode |
|---|---|---|
| GetWinFlags, `__WINFLAGS` | 0419h | 0C29h: Enhanced, and paging. Without a swap file (`Paging=off`) 0429h |
| INT 2Fh 1600h, which version | AL = 0 | AX = 0A03h |
| 160Ah, version and mode | no answer | no answer either |
| 1680h to 1682h, 168Bh, for other machines | no answer | AL = 0 |
| 1683h, which machine | no answer | AL = 0, BX = 1 |
| 1684h, the functions of a VxD | no answer | ES:DI, or 0:0 |
| 4300h, 4680h: extended memory, Standard mode | AL = 80h; AX = 0 | no answer |
| INT 31h 0400h, flags | 000Ah | 0005h |
| 0001h, a selector that is free already | error | no error |
| 0008h, more than 1 MB and not whole pages | no error | error |
| 0500h, MemManInfo, GetFreeMemInfo | only what is free | all numbers; those of TOOLHELP and DPMI are the same |
| 0501h with 0 bytes | no error | error |
| 0702h and 0703h, about pages; 0E00h, the coprocessor | not tried | no error; 0E00h gives AX = 0034h |
| 0900h to 0902h | always on | the program's own interrupt flag, which CLI and STI change too |
| An unknown function of INT 31h | the DOS extender crashes | error, AX as it was |
| GlobalCompact(-1) | keeps the code that was called last | throws out all code that can go |
| TIMER: what it refuses | error 97 | no error; 8 events at a time, not 15 |
| The BIOS's ticks (0040:006C) and DOS's time | one follows the other | each goes on by itself |
| The command line of the shell | 4 spaces | 3 spaces |

**Virtual device drivers with functions for programs** (`src/kernel/virtual_devices.cpp`, program `whatmode`): VPICD (3), VTD (5), REBOOT (9),
VDD (0Ah), VMD (0Ch), VKD (0Dh), VCD (0Eh), SHELL (17h), PAGEFILE (21h) and VTDAPI (442h). Ralf Brown's list has their functions as far as
they are known. neo3x gives the address of each, with its version as function 0, and refuses unknown functions as each of them does. It has:

- **VTD**, the clock: 0100h in ticks of the PC's clock chip, 0101h and 0102h in milliseconds.
- **PAGEFILE**, the swap file: 1 names the one of SYSTEM.INI, but with no size, since Linux does the swapping; 3 says how large it is now: 0.
- **SHELL**: 13h, which USER calls before each box for an error, so that Windows comes in front of a DOS program; 14h, with AX = 1 and then 0, while it switches with Alt+Tab; 1, how the time is shared.
- **VCD**, the serial ports: 1 says which there are: none. Control Panel's "386 Enhanced" first says "Unable to initialize ports" then, as
  on the original on a PC without ports, and opens with an empty list. Its "Virtual Memory" wants to read the hard disk itself (INT 13h, 25h and
  21h in real mode). neo3x refuses that and the terminal says so, because drive C: is a folder; the window then explains that there can be no
  permanent swap file on this disk. Nothing that is set there has an effect on neo3x.

**What neo3x does not do:**

- VxDs of programs (.386 files) cannot run. What they ask in SYSTEM.INI is not read; a program that looks for one gets 0:0.
- 1688h and 168Ah ("MS-DOS") give a program the table of all selectors, to write into it; here it belongs to Linux. The terminal says so when a
  program asks. That is the same in Standard mode.

**MS-DOS and FreeDOS** differ a little, 6.22 as 7.1, in both modes, and neo3x answers as FreeDOS: 4400h for a file gives 4002h, not 0002h;
DeletePathname leaves 4100h in AX after success, not 0002h; 6602h with the same code page gives error 2, not 1. MS-DOS is right for what programs
expect (M14).

## What KERNEL calls in USER, measured

The program `boot` ran on the original with stand-ins of our own for GDI.EXE and USER.EXE that write down when they are
called. neo3x (`src/kernel/windows.cpp`) does the same:

- **The start:** SYSTEM, KEYBOARD, MOUSE, DISPLAY, SOUND, COMM, FONTS, OEMFONTS, GDI, USER, then the shell. USER loads the
  other fonts itself. The files of the fonts come from the `[boot]` lines `fonts.fon` and `oemfonts.fon`; GDI and USER always
  are GDI.EXE and USER.EXE.
- While GDI and USER start there is already a task, without a name and not in the list of tasks: GetCurrentTask gives it, and
  SetTaskQueue works on it. It is gone when the shell starts.
- **GetFreeSystemResources(0)** before a program is loaded, also the shell. Below 10 (percent), WinExec gives 8.
- **FinalUserInit** once, inside the first InitTask.
- **SignalProc** with 40h for a library before its own start function, and with 80h after its WEP. A library that refuses to start, or one
  whose own libraries are missing, gets 80h too. Loading a library again, or freeing it when others still use it, tells nothing.
- **UserYield** in place of the yield for Yield, WinExec and LoadModule, if the task has a queue; without a queue, and for OldYield and
  DirectedYield, it is not called.
- **IsUserIdle** when no task has an event. The original asks again and again; neo3x asks once and then sleeps.
- **ExitWindows(0, 0)** when the last task has ended. It ends in ExitKernel, which calls the WEPs.

## Left for later

- The original calls UserRepaintDisable.500 of DISPLAY around the end of a program. neo3x does not: its display driver never
  asks for the screen to be drawn again.
- The module table of the original gives the automatic data segment a least size with stack and heap; neo3x keeps the file's.
- KbdRst.123, DoSignal.139 and CVWBreak.205, which only the original KEYBOARD.DRV imports; 151 and 344 for WINOLDAP.
- GlobalNotify and discarding were compared by request (GlobalDiscard, GlobalCompact), not with a memory that is really
  full: the reference VM has less of it than neo3x. neo3x's own order of discarding has a test (`global_heap_full`).
- Not in neo3x, because no module of the installation and no program that we looked at imports them: 26, 53, 94, 116, 125, 141, 160,
  311, 314, 318, 328, 329, 332, 341, 343.

A difference with the books to keep in mind: the pseudocode in WI is of the debug and
retail KRNL386 together; neo3x needs the retail one.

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
- Our own measurements of 2027-01-01: Enhanced mode, on MS-DOS 7.1 and 6.22; SHARE.EXE of MS-DOS 6.22 and VSHARE.386.
- Ralf Brown, *Interrupt List*, INT 2Fh 16xxh: the functions of Windows and its virtual device drivers.
- Wine, `dlls/krnl386.exe16/vxd.c` and `int2f.c` (LGPL-2.1-or-later): how Wine answers in the place of such drivers; read for facts, no code copied.
- *(PR)* Microsoft, *Windows 3.1 Programmer's Reference* (1992), volumes 1 to 3; with the number of the volume. It and both books below
  are also in the archive of bitsavers.org.
- *(UW)* Schulman, Maxey and Pietrek, *Undocumented Windows* (Addison-Wesley, 1992),
  chapter 5, KERNEL. The numbers are its pages.
- *(WI)* Matt Pietrek, *Windows Internals* (Addison-Wesley, 1993): chapters 1 (start),
  2 (memory), 3 (tasks and modules) and 6 (scheduler). Both books were read in scans at the
  Internet Archive, for facts; none of their code or pseudocode is copied.
