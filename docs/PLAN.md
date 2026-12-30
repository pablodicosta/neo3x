<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# neo3x plan

What neo3x is to do, and in which order. How it is built is in docs/ARCHITECTURE.md, what it must always do in
docs/INVARIANTS.md. Work goes one milestone at a time (CLAUDE.md).

## Phase 2

Decided so far (by the user, 2026-12-30):

- **TOOLHELP:** neo3x's own TOOLHELP.DLL, so that Object Packager and Dr. Watson work. The original reads KRNL386's
  private tables (docs/KERNEL.md, "TOOLHELP").

Wanted, without a phase yet: Windows for Workgroups 3.11, whose File Manager has a toolbar.

The rest of what phase 1 left out ("Out of scope" below) waits for a decision.

## Phase 1: the desktop (done, 2026-12-30)

### Outcome

- `setup/neo3x_setup.py MEDIA` creates a machine folder from a floppy image set, a folder with the floppy set (images, or the disks' copied contents) or an already-installed WINDOWS folder.
- `neo3x` boots Windows 3.1 in an SDL window and shows Program Manager.
- File Manager and the essential tools work: Notepad, Write, Paintbrush, Calculator, Clock, Cardfile, Calendar, Character Map, Control Panel (Color, Desktop, Fonts, Mouse, Keyboard, Date/Time, International), Solitaire, Minesweeper.

### Out of scope

- DOS programs and the MS-DOS Prompt;
- audio and MIDI;
- COMM, Terminal and networking;
- printing;
- 386 Enhanced mode and WfW 3.11;
- seamless mode (each program in its own Linux window), which would mean rewriting USER too;
- host clipboard and file associations;
- Mac.

### Milestones

1. **M0 Repo and dev tooling:** `git init`, CMake skeleton, CI-less local `make test`, COPYING/NOTICE. Then the tools of docs/DEVTOOLS.md. Exit criterion: `refvm.py launch` and `wait_for_text "Program Manager"` work on the reference VM (after M1), and kmcp and the DOSBox-X MCP list their tools in `claude mcp list`.
2. **M1 Installer:**
   - Find the media: image files, a folder of images, a folder of disk contents (`DISKn` folders or merged), or an installed folder (which is imported directly).
   - For disks: merge all disk contents into `C:\W31SETUP` on a new raw FAT16 disk image (mtools).
   - Write `SETUP.SHH` for unattended Setup: `SETUP /H:` with VGA, PS/2 mouse, US keyboard, `C:\WINDOWS`, no tutorial.
   - Boot FreeDOS (kernel and FreeCOM; Setup brings its own XMS manager) from a generated boot floppy in headless QEMU TCG. Progress is read from serial-port milestones and the screen text.
   - `AUTOEXEC.BAT` runs Setup, then `ECHO NEO3X_SETUP_COMPLETE>COM1`.
   - Extract `C:\WINDOWS` into `<machine>/drive_c`.
   - Done: see docs/INSTALLER.md.
   - Keep the QEMU disk image as the **reference VM**: real Win3.1 under `WIN /S`, used to measure the answers neo3x must give.
3. **M2 Native CPU core, and what the originals need of KERNEL:**
   - Native 16-bit PM entry and exit, the signal path, the LDT, virtual IF, and the trap stubs with their dispatch to C++.
   - In the reference VM, measure what USER and GDI take from KERNEL besides the functions they import: which of its tables they read or write, what they expect in registers and memory when they are started, and in which order modules are loaded. Published descriptions first, then behaviour in the VM, then disassembly of USER's and GDI's side for what is still open. docs/KERNEL.md has the method, the first survey and the open questions; complete it.
   - Exit criterion: nasm fixtures pass. They run 16-bit code in several segments, call C++ through a stub and return, touch a not-present segment that the host then supplies, and raise a #GP that the host reports. docs/KERNEL.md lists the private interface.
   - Done: see docs/CPU.md and docs/KERNEL.md. The dependence is narrow: published layouts only.
   - **Decision point:** if USER and GDI turn out to depend on KRNL386's internals too widely, stop and decide with the user before M3.
4. **M3 KERNEL and DOS:**
   - In this order: the loader; global and local memory; tasks; files, settings and resources; the small functions (atoms, strings, selectors); INT 21h for programs that call it directly.
   - Test programs (NE files built from nasm sources) run both in the reference VM, on the original KRNL386, and in neo3x. Their results must be the same.
   - Exit criterion: the test programs give the same results in both. They load a DLL, allocate, move and discard memory, switch between two tasks, and read and write files and .INI settings.
   - Done: 13 programs, about 1,700 recorded lines. docs/KERNEL.md has the findings and what is left for M4.
5. **M4 Driver framework, SYSTEM, KEYBOARD and MOUSE:**
   - The drivers are built-in modules like KERNEL (decided by the user at the start of M4): no generated files, `SYSTEM.INI` stays untouched.
   - Timers:
     - SYSTEM.DRV entry points: CreateSystemTimer/KillSystemTimer, Enable/DisableSystemTimers, GetSystemMsecCount, InquireSystem.
     - The guest-thread timer signal, which also counts the BIOS ticks (0040:006C), and the calls on a stack of their own.
   - Keyboard: Enable/Disable with keybd_event injection, ToAscii, VkKeyScan, MapVirtualKey, OemToAnsi/AnsiToOem, GetKeyboardType.
   - Mouse: Inquire, Enable with mouse_event injection.
   - The start of Windows up to USER, and what KERNEL calls in USER.
   - Exit criterion: GDI.EXE and USER.EXE load, and USER asks for the display driver.
   - Done: docs/DRIVERS.md, and "What KERNEL calls in USER, measured" in docs/KERNEL.md. GDI and USER make the same calls of KERNEL as on the original up to that point.
6. **M5 Display driver:**
   - Enable/Disable and the GDIINFO, ColorInfo, RealizeObject (pens, solid/hatch/pattern brushes), BitBlt (all 256 ROP3, mono↔colour with text and background colours), Output (polyline, scanlines, rectangle, styled lines), ExtTextOut/StrBlt (FONTINFO glyphs, opaque, clipping), Pixel, ScanLR, EnumObj, EnumDFonts, Control, GetCharWidth, DIB functions (SetDIBitsToDevice, StretchDIBits, DeviceBitmapBits, CreateDIBitmap), and the cursor (SetCursor/MoveCursor/CheckCursor drawn by the host).
   - StretchBlt is not there, as in the original VGA driver: GDI does it itself.
   - The window, with keyboard and mouse. TIMER, which MMSYSTEM needs for its clock.
   - Exit criterion: the drawing tests give what the original driver gives, and Program Manager draws.
   - Done: docs/DRIVERS.md. At 640×480, Program Manager and the other programs tried are the same as on the original, pixel for pixel, in the VGA's colours.
7. **M6 Desktop and apps:**
   - Boot to Program Manager. Go through the essential tools listed under "Outcome".
   - Exit Windows quits the host cleanly. INI and group changes persist in `drive_c`.
   - Done: sessions with the essential tools show and save the same on neo3x as on the original (docs/INVARIANTS.md, M6). What a
     program does wrong is shown in USER's boxes and, in more detail, on the standard error output.

### Risks, and what became of them

1. ~~**Win3.1 Setup under FreeDOS, including Setup's Standard-mode Windows phase.**~~ Works (M1): FreeDOS 1.4, Setup's own XMS manager, two questions answered from the screen (docs/INSTALLER.md).
2. **USER and GDI on another KERNEL.** The project w16 reports that it works (docs/KERNEL.md, Prior work). Measured in M2: they read no task database, no module table and none of KERNEL's variables. They do depend on the layout of the local heap, on registers that KERNEL's functions leave alone, and on their `__GP` tables, which KERNEL has to consult when a pointer faults. All of these are published. Errors were measured in M6. Low memory and printing are still open.
3. ~~**How Linux reports #NP and #SS** and their error codes.~~ Settled (M2): SIGBUS, with the selector as the error code; the instruction can be run again (docs/CPU.md).
4. **PUSHF/POPF can't show the virtual IF.** Accepted, as DPMI hosts do.
5. **Some Win3.1 code may assume ≤ 8 bpp.** So far (M5) only Help, whose links are black then ("What looks different from a VGA" in docs/DRIVERS.md). Fallback: an 8-bit palette device.

### How it was checked

- `make test`:
  - nasm CPU fixtures run natively;
  - KERNEL and DOS test programs give the results recorded from the original KRNL386 in the reference VM;
  - timers (program `timers`): it creates a system timer, then spins on a flag that only the timer's function sets, making no calls; it must finish. The function is held back while the virtual IF is 0;
  - the display driver (ROP3, patterns, lines, text, DIBs): the programs draw on bitmaps, and the bits are those of the original driver.
- `make milestone` also compares pictures of the whole screen with those of the original, pixel for pixel.
- Installer: run on the user's 3.1 floppy set, on a folder holding the set, and on an installed folder. Check that `drive_c/WINDOWS` holds KRNL386.EXE, USER.EXE, GDI.EXE, PROGMAN.EXE and WINFILE.EXE.
- Headless boot:
  - `neo3x --machine M --headless --input-script -` with the lines `idle`, `picture pm.ppm`, `quit`;
  - the trace shows the module loads;
  - OCR (tesseract) finds "Program Manager".
- Input script:
  - File → Run `winfile`, then `notepad`;
  - type text and save it as `C:\TEST.TXT`;
  - check the file on the host.
- Tooling:
  - `refvm.py launch` + `wait_for_text "Program Manager"` + `screen_text` works on the reference VM;
  - `int_trace` produces INT 21h/31h lines while Win3.1 starts;
  - `kmcp` and the DOSBox-X MCP show their tools in `claude mcp list`;
  - code-graph `project_map` answers for neo3x.
- Manual: the user opens every essential tool in the desktop window and compares with the reference VM.
