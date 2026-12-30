<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# The drivers

SYSTEM, KEYBOARD, MOUSE, DISPLAY, SOUND, COMM and TIMER are neo3x's own (`src/drivers/`).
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
- **System modal boxes**, such as those for errors. USER locks the task (LockCurrentTask) and looks for input without end,
  each time by KERNEL's GetTaskQueueES. When a locked task has done that 1000 times without any input, neo3x waits there for the
  next input or tick *(tested)*.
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
0 where the original gives 0. DoBeep (17) takes one word: the type that MessageBeep got, or FFFFh.

## TIMER

Program `clock`. TIMER.DRV is the driver behind MMSYSTEM's timeGetTime. MMSYSTEM is loaded by the `[boot]` line
`drivers=mmsystem.dll` when the first program starts, and opens it with USER's OpenDriver, under the name in the line
`timer=` of `[drivers]`. The original programs the clock of the PC through its ports. neo3x puts its own module in the
place of the file when Windows loads it (`Kernel::ReplaceFile`); the file is not read.

w16 describes the messages (its `ARCHITECTURE.md`, section 21); the program compares the answers:

| Message | Answer |
|---|---|
| 1 load, 2 enable, 3 open, 5 disable | 1 |
| 9 install | 2 |
| 800h end an event | 97 (cannot be done): there is none |
| 804h begin an event | 0, no event. **neo3x has no timer events yet:** they come with sound |
| 808h time | milliseconds |
| 80Ch capabilities (address, 4) | 0, and the shortest and longest time of an event: 1, FFFFh. 97 for another size |
| 810h, 814h begin and end a period | 0 for 1 to 55 ms, else 97 |

The original answers 97 to all of MMSYSTEM's messages until it has got 1 and 2.

## DISPLAY

Programs `colors`, `blits`, `lines`, `letters` and `dibs` call the driver directly, on bitmaps of their own. `draws` draws
with GDI and USER, `desktop` uses Program Manager and other programs, and their pictures of the screen are the same, pixel
for pixel, as with VGA.DRV.

### The device

- **24 bits per pixel, one plane** (blue, green, red), no palette, 640x480 to 4096x4096 (`--size`). A VGA has 16 colours, so
  Windows looks as on a true-colour card.
- Everything else in GDIINFO is a VGA's: 96 pixels an inch, and what the driver can draw. GDI makes curves, areas, wide lines
  and StretchBlt out of that.
- **The number of colours is 32767.** With -1, which means "more than fit", Minesweeper draws in black and white. With
  32767 its picture is the original's.
- The pixels are in neo3x's own memory, not in a segment (`Screen`). The guest's thread draws; the window's takes
  copies. The mouse pointer is only in the copy, so drawing never has to hide it.
- Bitmaps are in the guest's memory, in the format that GDI expects: rows of an even number of bytes, and in one of more
  than 64 KB no row crosses from one segment into the next.
- **StretchBlt:** VGA.DRV has none, and neither has neo3x. GDI does it with BitBlt and DeviceBitmapBits.
- SaveScreenBitmap keeps one part of the screen, which USER uses for menus.

### What a colour is on a monochrome bitmap

- **Black or white** (program `colors`): the driver takes the nearest of the VGA's 16 colours. C0C0C0h, lime, yellow, fuchsia,
  cyan and white are white; black, maroon, green, olive, navy, purple, teal, 808080h, red and blue are black.
- **The nearest colour:** black if the largest of the three values is at most 64. A grey if the smallest and the middle one together are
  more than the largest, and twice the smallest is at least the middle one: up to 160 the dark grey, up to 223 the light one, else white.
  Otherwise the parts that are the largest, and the middle one if twice it is more than the largest and the
  smallest together; from 192 it is the bright colour.
- **A solid brush** becomes a pattern: level = (red + 2 green + blue + 4) / 16, against an 8x8 Bayer matrix. The levels 16 and
  48 have patterns of their own (88 22, DD 77).
- From monochrome to colour, 0 is the colour of the text and 1 that of the background. The other way, the
  background's colour becomes 1 and all others 0.

### Brushes and lines

- A pattern or hatch starts at the origin that RealizeObject gets. Its colours: a hatch has them from its realization, a
  monochrome pattern from the text and background colours at the time of drawing.
- With a transparent background, the gaps of a hatch stay as they are only in Output, not in BitBlt.
- **Broken lines:** one counter runs through a whole polyline. It grows by 64 for each pixel along x and by 85 along y (also at 45
  degrees), and its bits 8 to 10 choose a bit of the style: dash E7h, dot AAh, dash-dot E4h, dash-dot-dot EAh.
- A polyline of one point, and a pen of no style, draw nothing.

### Text

- GDI brings the letters: a font of Windows in memory, also for TrueType. The driver only copies their pixels.
- Bold is made by drawing a letter twice, one pixel apart, if the text's weight is 700 or more and the font's is less.
  Each letter is then 1 wider, but GetCharWidth says 2.
- The remainder of a justified line is given out like the error in a line's slope, one pixel at a break when the error
  gets to 0 or below. Measuring takes letters that the font does not have for breaks.
- GetCharWidth reads on behind the table for letters that the font does not have.
- ExtTextOut returns 0 when it has drawn.

### Device-independent bitmaps

- DeviceBitmapBits puts the upper left corner of the DIB on that of the bitmap, also if it has fewer lines. GDI's StretchBlt
  relies on that. (A DIB with more lines than the bitmap ends the original driver with a fault. neo3x leaves them out.)
- It returns the number of lines, and 1 for a compressed DIB. Without a place for the bits it only fills in biSizeImage.
- A program can get 1, 4, 8 and 24 bits. For 8 bits the table is always the same: the VGA's 16 colours, a cube of 6 by 6
  by 6, and greys. neo3x refuses to compress.

### What looks different from a VGA

- Colours are shown as they are, not as a pattern of the nearest of 16. (A VGA also shows its own colours a little
  differently: C0C0C0h as C0C7C8h, 000080h as 0000A8h.)
- Inverting any colour other than black and white gives another result: a VGA inverts the number of the colour, 24 bits
  its value.
- On a VGA, where a byte holds eight pixels, USER moves windows of classes with CS_BYTEALIGNWINDOW, such as all dialogs, to
  the nearest multiple of 8 from the left. Here it does not (found with a driver that claimed four planes, which made it do
  so). The test programs put dialogs at such places themselves.
- Paintbrush's palette has colours that a VGA has to mix.
- **Help shows its links in black.** WINHELP does that on every display with 15 or more bits per pixel.

Not there: the escapes that VGA.DRV's Control answers for the colour table. Its answer to QUERYESCSUPPORT says so.

### Mouse trails

The escape MOUSETRAILS (39), which Control Panel uses, gets a word (program `trails`):

| Word | What it does | Written to WIN.INI |
|---|---|---|
| 1 to 7 | so many copies of the pointer follow it; more than 7 is 7 | yes |
| 0 | off | yes |
| -1 | on, as long as the last time | yes |
| -2 | off | no |
| -3 | on | no |

- The answer is the length, negative while it is off: FFF9h is -7, which is also what holds before anything is set.
  QUERYESCSUPPORT for 39 gives the same; when the length is 0, it gives 1.
- The setting is `MouseTrails` in the section `[windows]`; it is written only if the length changes. The driver reads it when it
  starts, and limits it to 7.
- neo3x draws the trail in the picture for the window (`Screen::TakePicture`), at the places the pointer had in the pictures
  before. When the pointer rests, one copy goes with each picture.

## The window

`src/host/window.cpp`, with SDL2. The process's first thread shows the picture and collects keys and
mouse movements, and Windows runs in another. So the window answers whatever Windows does.

- It takes a new picture only after something was drawn, at most one every 8 ms. When nothing happens, neither thread
  uses the processor.
- Keys go by their place on the keyboard, as scan codes; Windows' own layout makes characters of them.
- **The mouse** goes to USER as an absolute place (flag 8000h, 0 to 65535 across the screen), so Windows' pointer
  is always where the host's is, without acceleration.
- When the window loses the focus, all keys that are down are released, so that Alt does not stay down after Alt+Tab.
- Its size can be changed: the picture keeps its shape, and is sharp when each pixel becomes a whole number of the monitor's.
- **Closing it is like switching the PC off:** neo3x ends as soon as changed settings are written; what programs have not saved is lost.
  Ctrl-C in the terminal does the same. Exit Windows ends it in order.

## How far Windows starts

With the original GDI.EXE and USER.EXE of an installed machine, Windows starts to Program Manager. **GDI and USER make the
same first 1,650 calls of KERNEL, in the same order and from the same places, as on KRNL386.** Then USER converts the first
icon to the screen's colours, which takes other calls with 24 bits than with 4. `make test-vm` compares them.

The programs of phase 1 work: Program Manager, File Manager, Notepad, Write, Paintbrush, Calculator, Clock, Cardfile,
Calendar, Character Map, Control Panel, Solitaire, Minesweeper and Help. The sessions in `tests/kernel` (`writing`,
`painting`, `games`, `panel`, `folders`, `trouble`) use them as a person does, on the original and on neo3x, and compare the
pictures and the files that they save.
