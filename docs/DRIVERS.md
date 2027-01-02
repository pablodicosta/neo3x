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

neo3x has no serial ports: COMM's functions take their arguments and answer as the original does when a port is not open (program `devices`),
with FFFFh or 8000h for an error, and 0 where the original gives 0.

SOUND is, as Setup leaves it, MMSOUND.DRV: its functions for voices do nothing and answer 0. Only DoBeep (17) does something. USER's MessageBeep
calls it with its own argument (measured on the original with and without a Sound Blaster, by the writes to the speaker's port):

- FFFFh: the PC's speaker, with 1193182 / 1594 = 749 Hz. The original counts in a loop for as long as it lasts, so a faster PC beeps shorter. neo3x
  takes 0.1 seconds.
- Anything else: MMSYSTEM's sndPlaySound with the event of [sounds] in WIN.INI (SystemDefault, 10h SystemHand, 20h SystemQuestion, 30h
  SystemExclamation, 40h SystemAsterisk), without waiting for its end. An event without a sound, or with a file that is not there, gives the default
  one. Only if nothing can be played, because there is no device, the speaker beeps.

## Sound

MMSYSTEM, the MIDI Mapper and the drivers for MCI are the original's. Below them is one driver of neo3x's, NEO3X.DRV, which is on no disk:
SYSTEM.INI names no driver for sound after Setup, and neo3x answers MMSYSTEM's questions for `wave=`, `midi=` and `joystick=` in its section
[drivers] as if this one were there (`Settings::Assume`). Lines that are there win. Control Panel's list of drivers has only what is in the file.

MMSYSTEM loads it, asks for its functions by their names (wodMessage, widMessage, modMessage) and sends them the messages that Microsoft's
Multimedia DDK describes (its quick reference, `mddkqh.hlp`). The programs `waves`, `records` and `tunes` compare them with the original with a
Sound Blaster and an Ad Lib card, whose drivers are on Windows' own disks; QEMU has such cards (`tools/w31run.py`). What they found:

- **Whom to tell** (MMSYSTEM's DriverCallback, 31): a window, a task or a function. MMSYSTEM refuses a function that is not in a library, in code that
  never moves: it is called as an interrupt.
- **One program at a time** has the device; the next one gets error 4.
- **A block is done** when it has been heard to its end, not before: MCIWAVE asks for the position at that moment, and Media Player goes back to the
  beginning only if it is the end.
- **Positions** are in bytes or samples. A question for milliseconds or SMPTE is answered in samples; MMSYSTEM's callers have to look.
- **A loop** of n is played n times altogether. Its blocks are given back when it is played for the last time.
- **Prepare and unprepare:** the driver says that it does not do it (8), and MMSYSTEM does.
- **Recording:** stopping gives back the buffer that is being filled, however full; the others stay until a reset. QEMU's card has no microphone, so
  how buffers are filled is as the DDK describes it.

**On the host** (`src/sound/`) a player mixes the blocks, the notes and the beep into 44100 Hz, 16 bits, two channels. Samples of the source at a
rate that divides this are there unchanged, with straight lines between them. SDL plays it, from the first sound on. The microphone is open only
while a program records. `--sound FILE` and `--microphone FILE` take files in their place.

SDL gets to the sound through PulseAudio's interface, also with PipeWire. Its direct way to PipeWire got stuck once (SDL 3.4.18, PipeWire 1.6.9),
when the user changed the output from a USB card to another: one thread of SDL's held the lock of the old device and waited for the new one to be
ready, and the thread that has to deliver sound for the old one waited for this lock. Neither ran code of neo3x. PipeWire's session manager did not
answer anyone any more, so no program on the PC had sound until it was started again. SDL knows it (its issues 15075 and 17077) and has corrected it
for 3.6. With PulseAudio's interface, a program that gets stuck loses only its own sound. Not reproduced: 1,300 changes between two cards of
`module-null-sink` went well in both ways. When neo3x ends, it leaves SDL's sound alone, because SDL would wait for such a thread for ever.

**MIDI** is played by a synthesizer from Neo98 (`src/sound/synth.cpp`): simple waves with envelopes, without samples of instruments.

- The device calls itself "Ad Lib". The MIDI Mapper's settings (MIDIMAP.CFG) name the devices, and Setup leaves "Ad Lib" chosen. With any other name
  Media Player says that the setup refers to a device that is not installed.
- For such a device the MIDI Mapper sends only the simple version of a tune: channels 13 to 16, with the drums on 16. In General MIDI they are on 10,
  and 16 is a channel like others. The synthesizer takes 16 for drums until there is a note on one of the first twelve channels.

**The volume** belongs to the device: programs ask for it and change it without opening the device, and it stays when one opens it. The drivers on
Windows' disks refuse both (error 8), so neo3x answers as the DDK describes it (program `volumes`).

**The joystick:** Windows' disks have no driver for one, so the answers are as the DDK describes them (program `sticks`). MMSYSTEM asks for the
position with message 901h, for the capabilities with 802h. There is one joystick with three axes from 0 to 65535 and four buttons, the first one
that SDL finds; the cross of a gamepad counts as the stick. Without one the position is answered with 167 (it is not connected).

## The CD-ROM drive

`src/drivers/cd_rom.cpp`, adapted from Neo98, answers as MSCDEX 2.25 with its driver does; program `cds` compares them.

- **INT 2Fh with AH = 15h:** 1500h gives AL = FFh, one drive in BX and its number in CX; 150Bh BX = ADADh, and AX is not 0 for a CD-ROM drive; 150Ch the
  version, 0219h. A drive that is none gives error 0Fh, an unknown function error 1, with the carry flag. Functions with a buffer do nothing
  in protected mode: DOSX does not translate the pointer.
- **With addresses of real mode** (INT 31h 0300h) these work too: 150Dh the letters, 1508h reads sectors, 1505h the descriptors, and 1510h sends a request to
  the drive. MCICDA.DRV, the original's driver for audio CDs, does everything with 1500h, 150Ch, 150Dh and 1510h.
- **Requests** have their status at 3: 0100h done, 0200h more while music plays, 8102h without a CD, 8103h for an unknown request, 810Ch for one that cannot be, such
  as playing a track with data. Places on the CD are sectors, or times (minutes, seconds, 1/75) that begin at 2 seconds.
- Without a CD-ROM drive nobody answers, as on a PC without MSCDEX.

The drive plays by itself (`src/sound/cd_player.cpp`): its sectors go to the host with all other sound, and it stops when the CD is taken out. Setup names
MCICDA.DRV in SYSTEM.INI but leaves the file on the disks; neo3x's installer adds it. On a machine from before that, Control Panel does it: Drivers, Add, "[MCI] CD
Audio", with the disks in drive A:.

QEMU's drive plays no music, so what MCI answers (program `albums`) was compared with the original in DOSBox-X, with the image of the same CD. DOSBox-X
fails where neo3x does as Microsoft describes: `play` goes on after `pause`, and `status position` works after `seek`.

## TIMER

TIMER.DRV is the driver behind MMSYSTEM's timeGetTime and timeSetEvent. MMSYSTEM is loaded by the `[boot]` line
`drivers=mmsystem.dll` when the first program starts, and opens it with USER's OpenDriver, under the name in the line
`timer=` of `[drivers]`. The original programs the clock of the PC through its ports. neo3x puts its own module in the
place of the file when Windows loads it (`Kernel::ReplaceFile`); the file is not read.

w16 describes the messages (its `ARCHITECTURE.md`, section 21); the answers were compared with the original's:

| Message | Answer |
|---|---|
| 1 load, 2 enable, 3 open, 5 disable | 1 |
| 9 install | 2 |
| 800h end an event (its number) | 0; 97 if there is none with this number, or it has happened already |
| 804h begin an event (address) | its number, or 0. At the address: the time in ms, the resolution, the function, a double word of the program's, and 1 if it is to happen again and again |
| 808h time | milliseconds |
| 80Ch capabilities (address, 4) | 0, and the shortest and longest time of an event: 1, FFFFh. 97 for another size |
| 810h, 814h begin and end a period | 0 for 1 to 55 ms, else 97 |

The original answers 97 to all of MMSYSTEM's messages until it has got 1 and 2.

- There can be 15 events at once. Without a time there is none; without a function there is one that calls nobody.
- The function is called as an interrupt, with interrupts on: its number, 0, the program's double word, and two double words of 0. It may end its event.
- An event that was due while the function was still at work is made up for afterwards, but for more than a second. Events have a stack of their own,
  because the timers of SYSTEM may interrupt them.

## DISPLAY

Programs `colors`, `blits`, `lines`, `letters` and `dibs` call the driver directly, on bitmaps of their own. `draws` draws
with GDI and USER, `desktop` uses Program Manager and other programs, and their pictures of the screen are the same, pixel
for pixel, as with VGA.DRV.

### The device

- **Two kinds of screen.** Without an option 24 bits per pixel, one plane (blue, green, red), no palette: a VGA has 16 colours, so
  Windows looks as on a true-colour card. With `--colors 256` 8 bits per pixel and a palette ("256 colours" below). Both from 640x480 to
  4096x4096 (`--size`).
- Everything else in GDIINFO is a VGA's: 96 pixels an inch, and what the driver can draw. GDI makes curves, areas, wide lines
  and StretchBlt out of that.
- **The number of colours is 32767** with 24 bits, and 20 with a palette, as on S3's. With -1, which means "more than fit", Minesweeper draws in black and white. With
  32767 its picture is the original's.
- The pixels are in neo3x's own memory, not in a segment (`Screen`). The guest's thread draws; the window's takes
  copies. The mouse pointer is only in the copy, so drawing never has to hide it.
- Bitmaps are in the guest's memory, in the format that GDI expects: rows of an even number of bytes, and in one of more
  than 64 KB no row crosses from one segment into the next.
- **StretchBlt:** VGA.DRV has none, and neither has neo3x with 24 bits. GDI does it with BitBlt and DeviceBitmapBits.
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
- BitBlt may be asked for more than the source has. Only the pixels that the source has are copied; where it has none, the target stays as it is. S3's driver
  does the same. Programs rely on it: a card game copies 71 x 122 pixels from a new memory device context, whose bitmap has one pixel, over what it has just drawn.
  With StretchBlt, a source that goes beyond the right or the lower edge draws nothing; if it begins before the left or the upper one, the originals
  draw what is in memory there, each something else.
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

## 256 colours: what to compare with

A trial before M8 (2026-12-30) looked for an original to measure and to compare pictures with: Windows 3.1 from the user's disks in DOSBox-X
2026.07.02 (`machine=svga_s3trio`), 640x480, with display drivers of S3 from the user's own files. **It works.**

- **Two versions of S3's driver run:** the one for the 864 (1.41B5) and the one for the Trio64V (1.70.04), with `color-format=8` in SYSTEM.INI. Both
  refuse Standard mode, so this Windows runs in 386 Enhanced mode, each driver with its own VDD. The driver's drawing is the same code.
- **It can be read exactly:** the companion of the DOSBox-X MCP gives the screen as numbers of colours, and the palette (6 bits a colour).
  Keys go in as scan codes, all of a combination in one request. Without COM1 the test programs ask by files on C:, as on neo3x (`ask.inc`).
- **It repeats:** a second run gave the same results and pixels. A program takes 2 to 4 seconds.
- **The palette** begins and ends with 10 fixed colours. In between the driver has colours of its own until a program brings a palette: 200 colours
  of a program came to the numbers 10 to 209. AnimatePalette changed only the palette, no pixel. Both versions gave the same.
- **How far the two agree:** in 2,360 of 2,399 lines that `colors`, `blits`, `lines`, `letters` and `dibs` write. Of the other 39, what the VGA driver
  gives in 16 colours decides 29: 28 times the Trio's driver agrees with it, once the 864's. The other 10 are letters that are bold or
  spaced wider. In pictures they differ in hatched and filled shapes with a transparent background, and inside round rectangles; each has
  mistakes of its own there.
- **What counts as right:** first what Microsoft's documentation of drivers says (DDK, below). S3's two versions share code, so that they agree is no
  proof. The third opinion is the VGA driver: each line that neo3x writes and each pixel that it draws has to be as from S3's or from the
  VGA's, and the few that are not are listed by number, with the reason, in tests/kernel/programs.py.
- **Microsoft's 8514.DRV** from the user's disks starts, but draws lines in a way that DOSBox-X does not emulate, and shows no picture.
- `dibs` ends early on both because it passes colours as for a driver without a palette. The program `bits` does the same through GDI.

**What S3's driver does wrong**, or in another way; neo3x follows the documentation or the VGA driver there:

- A bitmap of 24 bits a pixel comes out in colours that have nothing to do with it. neo3x takes the nearest of the palette on the screen.
- Round rectangles and ellipses with a wide pen are not filled, so Calculator's buttons are not white.
- On monochrome bitmaps a hatch ignores its colours; overlapping moves lose some bits.
- ExtTextOut cuts off a text at a box that is only to be filled.
- It has no broken lines and no bold letters. That is allowed: GDIINFO says so, and GDI does it.

**What neo3x has from it:** the straight lines of a hatch are at the edge of its 8x8 pixels, not in the middle; a monochrome pattern keeps its bits on
a monochrome bitmap.

### How a driver with a palette works

From Microsoft's documentation of drivers ("Windows 3.1 Device Drivers", dos-help.soulsphere.org/ddag31qh.hlp: Color Palettes, SetPalTrans, ColorInfo,
UpdateColors), and measured:

- A pixel is a number. The first and the last ten colours never change: a VGA's 16 and C0DCC0h, A4C8F0h, FFFBF0h, A0A0A4h (both drivers have
  A4C8F0h where the documentation has A6CAF0h).
- **GDI decides everything about programs' palettes.** The driver keeps the colours (SetPalette, GetPalette), and a table from the numbers in the
  drawing program's palette to those on the screen (SetPalTrans, GetPalTrans; null for none). Of the original GDI only null was seen: it gives
  a program's colours their numbers on the screen when it realizes the palette, and bitmaps have these numbers too.
- **Into a bitmap from a DIB:** GDI has put a word in place of each colour in the table, its number, or 0 and FFFFh for black and white on a
  monochrome bitmap. With 24 bits a pixel it gives nothing, and the driver chooses.
- **Out of a bitmap into a DIB:** the last parameter is a table with a byte for each number, the one that the DIB has for it; with 24 bits a
  pixel it has the colours, blue, green, red and 0. The driver writes no colours into the DIB's own table, GDI does. The bytes at the end of a line stay.
- **StretchBlt** is worth having: GDI's own knows only the numbers in the program's palette, and turns the 20 colours that never change into
  others. The driver answers -1 for what GDI is to do. When it is mirrored, the source has a negative size, and its place is its end.
- **Which pixels GDI takes** (program `scaled`, 21 cases): one step for each pixel of the longer side; `behind` begins with half of the shorter
  side (rounded down) and grows by the shorter side; when it is more than the longer one, that is taken off, and the shorter side goes on. In
  a column of pixels that happens when both are the same, too. Of several that fall on one, the last stays.
- **The nearest colour** (program `mixed`, 512 colours): of the 20, the one with the least sum of the three squared differences; of two
  that are as near, the lower number.
- **A brush of another colour is mixed** from the 16, on 8x8 pixels (580 brushes, every pixel). For each part, red, green and blue: q = (part + 1) / 4,
  0 to 64. With m the largest q, b = 2 (m - 32) pixels are bright (0 if m is not above 32), the others dark. Of the bright ones, a part is lit in the
  first q - (64 - b) / 2; of the dark ones, in the first 2q. Lit parts give the bright or the dark one of the VGA's colours; all three white,
  or 808080h. "First" is the order of the Bayer square that monochrome brushes have, from its end.
- Program Manager writes its icons into the group files in the form that the screen has.
- **Open, for M21:** WinG tries several ways of drawing at its first start, and writes the ones it chose into WIN.INI, in the section [WinG]. In one of them it
  calls StretchDIBits with numbers of its palette (the last parameter 1) and a table that it copied from the block of its own bitmap (at 850h), where nothing
  was written. S3's driver shows the right colours at that point. That neo3x has no StretchDIBits of its own is not the reason: with one that leaves it to GDI,
  the table is the same. A program that does the same with a filled table looks as on the original.

## The window

`src/host/window.cpp`, with SDL2. The process's first thread shows the picture and collects keys and
mouse movements, and Windows runs in another. So the window answers whatever Windows does.

- It takes a new picture only after something was drawn, at most one every 8 ms. When nothing happens, neither thread
  uses the processor.
- Keys go by their place on the keyboard, as scan codes; Windows' own layout makes characters of them.
- **The mouse** goes to USER as an absolute place (flag 8000h, 0 to 65535 across the screen), so Windows' pointer
  is always where the host's is, without acceleration.
- **The bar below Windows' screen** (`status_bar.cpp`) has a floppy and a CD with the names of the disks that are in. neo3x draws it itself, with the letters
  of SSERIFE.FON from the user's Windows, so it needs no toolkit until M16. For files it asks the desktop's portal
  (`org.freedesktop.portal.FileChooser`), which shows KDE's or GNOME's own dialog. The host's pointer is seen only over the bar.
- When the window loses the focus, all keys that are down are released, so that none stays down for Windows.
- **Shortcuts that the desktop has too**, such as Alt+Tab, Alt+F4 and Ctrl+Esc, are for Windows while the window has the focus (wanted by the user,
  2027-01-02). It asks for the whole keyboard while Alt or Ctrl is down, and gives it back then: the keys for the volume and the Meta key stay the
  desktop's. On Wayland that is the protocol keyboard-shortcuts-inhibit, which KWin grants in 0.2 ms; other desktops may ask the user first.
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
