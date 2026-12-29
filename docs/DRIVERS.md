<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# The drivers

SYSTEM, KEYBOARD, MOUSE, DISPLAY, SOUND and COMM are neo3x's own (`src/drivers/`).
This page says how they work, and what the original ones answer, which they repeat.

## Built in, like KERNEL

The drivers are modules made at the start (`Kernel::AddBuiltIn`): an NE image whose
exports are trap stubs, each served by a C++ function. No files are generated, and
`SYSTEM.INI` stays as Setup wrote it. (The first plan had the installer generate driver
files; with a loader of our own there is no need for them.)

- **Names.** The `[boot]` lines of `SYSTEM.INI` (`display.drv=vga.drv`) give a driver only the
  file name that programs see. `LoadLibrary("DISPLAY.drv")`, `"VGA.DRV"` and `"SOUND.DRV"`
  all find the module, and GetModuleFileName gives `C:\WINDOWS\SYSTEM\VGA.DRV`, as on the original
  (program `devices`).
- **Resources.** GDI and USER load bitmaps, cursors and icons from DISPLAY (GDI's first
  question is for the resource `OEMBIN` of the type `FONTS`). neo3x reads them out of the file that
  `display.drv=` names, the user's own VGA.DRV, each time Windows starts. Nothing is copied to
  another file. The code in VGA.DRV is not used. Without the file, DISPLAY has no resources.

## Interrupts

The hardware of a PC interrupts a program between two instructions, and the drivers
then call functions that USER gave them. In neo3x:

- **The clock** is a one-shot timer of Linux that sends the guest's thread a signal
  (`Cpu::BreakIn`, docs/CPU.md). It is set for the next tick, one every 54,925 microseconds. If
  neo3x was held up, the ticks come 1 ms apart until they have caught up; more than
  one second is dropped.
- **Input** comes from another thread through `InputQueue`, which sends the same signal.
- **`Drivers::Interrupt`** runs when the guest has interrupts on: it counts the tick
  at 0040:006C, calls the timers that are due, then hands over the waiting input.
  While interrupts are off (`CLI`) the signal is kept, and comes with `STI`.
- **On which stack.** The functions run on stacks of their own in KERNEL's data segment, one for
  timers and one for input, with DS = ES = SS and the direction flag clear. The program that was
  interrupted finds all its registers and flags as they were.
- A function that takes longer than a tick is not called again while it runs. A timer's
  function that faults is taken out, because it would fault again at each tick.
- **Nothing to do.** When every task waits, KERNEL asks USER's IsUserIdle once and then
  sleeps until the next tick or input, without using the processor. If no timer runs and no
  input can come any more, nothing could ever wake a task: neo3x ends and says so.

## SYSTEM

Program `timers`.

| Function | What it does |
|---|---|
| InquireSystem.1 | (0): DX:AX = 54,925, the length of a tick in microseconds. (1, drive): the kind of drive: 3 for C:, 0 for one that is not there |
| CreateSystemTimer.2 | (milliseconds, function): a handle, 18h for the first, the next 8 higher; 0 if all eight are in use |
| KillSystemTimer.3 | 0; for a handle that is not one, that handle |
| EnableSystemTimers.4, DisableSystemTimers.5 | no function is called while disabled. They do not count: one call is enough |
| GetSystemMsecCount.6 | milliseconds since the start, only while enabled |

- A time is rounded down to whole ticks, but at least one: 109 ms is one tick, 110 ms
  two. The first call comes after as many ticks as the others.
- The function gets the timer's handle in AX. Interrupts are on. It may use every register,
  and may remove its own timer.
- A timer can wake a task with PostEvent, from inside the function.

Not there, because no module of the installation imports them: 7 to 9 and 20.

## KEYBOARD

Programs `keys` (tables and conversions) and `input` (what USER is told). US layout,
code page 437.

- **Enable** gets USER's function and its table of 256 key states. For each key the function
  is called with AX = the virtual key, plus 8000h when it is released, and BX = the scan
  code, plus 100h for the extended keys (behind E0h). The driver only reads the
  states; USER writes them.
- A key that is held repeats as "pressed". Both Shift keys, both Ctrl keys and both Alt
  keys are the same virtual key.
- If both Shift keys are down, the release of the first is not told.
- **The number pad.** With Num Lock on its keys are digits, and Shift turns them back into
  arrows. Windows is then told that Shift was released before the key and pressed again after
  it, with the scan code 36h, whichever Shift it was.
- Num Lock has the scan code 145h, and Pause 45h. Ctrl with Num Lock is Pause, Ctrl with
  Pause is Cancel (Ctrl-Break). Print Screen has the scan code 1, and with Alt 0.
- The Windows keys and the menu key, which came later than Windows 3.1, are given as
  FFh, "unknown".
- **ToAscii** gives one character or none, never a dead key. It gives nothing for
  Alt with the number pad: USER makes that character itself.
- **The BIOS' byte 0040:0017** is where the driver keeps whether Num Lock is on (20h). It also sets
  1 for the right Shift, 2 for the left, 4 for Ctrl and 8 for Alt when such a key is pressed, and clears it when one is
  released, even if the other Ctrl or Alt is still down. Caps Lock (40h) and Scroll Lock (10h) change there only by
  ToAscii: whenever it gives no character for a pressed key, it copies them from the table of states. With the key 0
  it copies Num Lock too. So the state outlives a Windows session, and Num Lock may be on when one starts.
- VkKeyScan, OemKeyScan, MapVirtualKey, GetKeyNameText and the conversions between ANSI and OEM
  characters are tables, in `keyboard_layout.cpp`, compared for every value. An ANSI character
  without an OEM one becomes a similar one.
- Inquire gives 6 bytes: no double-byte characters, type 4 (101 or 102 keys). SetSpeed(-1), the
  question whether the speed can be set, answers 0; the host repeats keys.

Not there, because no module of the installation imports them: 126, 127, 136 and 137.

## MOUSE

Program `input`.

- **Inquire** gives 16 bytes: FFFFh (there is a mouse), 2 buttons, 30 messages a second, and 2 and 2 for
  acceleration.
- **Enable** gets USER's function. It is called with AX = what happened (1 moved, 2 and 4 the
  left button down and up, 8 and 10h the right one), BX and CX = how far to the right and down,
  in steps of the mouse, DX = 2, SI = DI = 0. A movement and a button are two calls. USER does the
  acceleration.

Not there, for the same reason: 4 to 7.

## SOUND and COMM

neo3x has neither. The functions take their arguments and answer as the originals do when there is no
device or the port is not open (program `devices`): SOUND 0 to everything; COMM FFFFh or 8000h for an error,
0 where the original gives 0.

## DISPLAY

Comes with M5. Until then it has its resources and the numbers of the functions
that USER and GDI ask for first. Any call ends neo3x with "Windows started up to the display
driver, which neo3x does not have yet".

## How far Windows starts

With the original GDI.EXE and USER.EXE of an installed machine, Windows starts up to USER's
first call of DISPLAY, Inquire. On the way, USER creates a timer that runs at every tick, and asks KEYBOARD and
MOUSE. **GDI and USER make the same 374 calls of KERNEL, in the same order and from the same places,
as on KRNL386.** `make test-vm` compares them.

GDI also sets a function for divisions by zero with INT 31h 0203h ("Functions for faults" in
docs/KERNEL.md).
