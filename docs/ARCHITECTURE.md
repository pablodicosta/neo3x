<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# neo3x architecture and phase 1 plan

## Context

neo3x runs Windows 3.1 natively on Linux by **rewriting its core**:
- **KERNEL** (KRNL386.EXE): the program loader, memory, tasks, files and settings;
- **DOS** (INT 21h), for the programs that call it directly;
- **the hardware drivers.**

Everything above the core stays original and comes from the user's disks: USER.EXE, GDI.EXE, the other libraries, the fonts and the programs.

**Why KERNEL is rewritten** (decided after M1; the first plan kept KRNL386 original):
- Nothing is emulated. KRNL386 starts as a real-mode DOS program, which a 64-bit Linux process can't run natively; without it there is no real mode, no CPU emulator, and no full DPMI host.
- neo3x itself loads programs, manages memory and switches tasks, instead of hosting a DOS machine that boots Windows.
- The size is known. The 99 modules and programs of an installed Windows 3.1 (VGA, no network) import 168 of KERNEL's entries, 7 of them constants; USER and GDI import 120. Three are used only by WINOLDAP.MOD, which runs DOS programs and is out of scope.

The approach and some code come from [Neo98](https://github.com/horvath456/neo98), which runs Windows 98 programs natively on Linux by rewriting the OS core; NOTICE lists what was adapted.

**Decisions:**
- Target Windows 3.1. Programs see **Standard mode**, so no WIN386/VxD layer is needed.
- KERNEL, DOS and the drivers are neo3x's own; USER, GDI and the programs stay original.
- Linux x86-64 only; Mac is out of scope.
- Native execution, no CPU emulation.
- GPL-2.0-or-later.
- The installer accepts three inputs:
  - a floppy image set;
  - a folder containing the floppy set (images, or the disks' copied contents);
  - an already-installed WINDOWS folder.

**Phase 1 outcome:**
- `neo3x-setup <media>` creates a machine folder.
- `neo3x` boots Windows 3.1 in an SDL window and shows Program Manager.
- File Manager and the essential tools work: Notepad, Write, Paintbrush, Calculator, Clock, Cardfile, Calendar, Character Map, Control Panel (Color, Desktop, Fonts, Mouse, Keyboard, Date/Time, International), Solitaire, Minesweeper.

**Out of scope for phase 1:**
- DOS programs and the MS-DOS Prompt;
- audio and MIDI;
- COMM, Terminal and networking;
- printing;
- 386 Enhanced mode and WfW 3.11;
- seamless mode (each program in its own Linux window), which would mean rewriting USER too;
- host clipboard and file associations;
- Mac.

**Wanted later** (the user, 2026-12-30):
- neo3x's own TOOLHELP, for Object Packager and Dr. Watson (see "TOOLHELP.DLL" below);
- Windows for Workgroups 3.11, whose File Manager has a toolbar.

## Architecture

```
original (from the user's disks)   USER.EXE  GDI.EXE  PROGMAN/WINFILE/apps  fonts  COMMDLG/SHELL
---------------------------------------------------------------------------------------------------------------
neo3x 16-bit stubs                 KERNEL  |  display, keyboard, mouse, system, sound and comm drivers
neo3x host (C++, one process)      native 16-bit CPU | KERNEL: loader, memory, tasks, files | INT 21h/2Fh
                                   display rasterizer | keyboard/mouse/timer | SDL2 window + event loop
```

**Execution model:**
- Win3.1 is one cooperative guest thread.
- All guest code is 16-bit protected-mode code and runs **natively**: LDT descriptors via `modify_ldt`, ring 3. There is no real mode.
- `INT n`, `CLI`/`STI` and `HLT`, plus #GP/#NP/#SS faults, arrive as signals. The host decodes them and serves them: KERNEL and driver calls, DOS, faults.
- #NP means that code touched a segment that isn't loaded or was discarded: KERNEL loads it and the instruction runs again.

**KERNEL:**
- A built-in module of the host. The loader connects each import of KERNEL to a 16-bit trap stub, and a C++ function serves it (the same mechanism as the drivers, below). Names and ordinals come from neo3x's own table; the user's KRNL386.EXE is not used. (Programs see KERNEL as an NE module like the others: neo3x builds its image at the start.)
- **Loader:** NE programs and DLLs, imports by name and ordinal, segments loaded on demand, floating-point fixups, resources.
- **Memory:** the global heap (each block a selector; movable and discardable blocks) and the local heaps, which live inside the programs' own data segments in KRNL386's format, because programs reach into them.
- **Tasks:** cooperative. A task runs until it waits or yields; the scheduler then picks the next one.
- **Files and settings:** directly on the host folder that is C:, with 8.3 names; the .INI functions.
- **Private interface:** USER and GDI also use undocumented KERNEL functions (`SetTaskQueue`, `SetTaskSignalProc`, `ExitKernel`, ...) and may read its task and module tables directly. Whatever they read must have KRNL386's layout; the rest is neo3x's own.
- **Sources:** the SDK and DDK documentation, published descriptions, GPL code from Neo98's own 16-bit KERNEL, and the behaviour measured in the reference VM. No Microsoft code is copied.
- **TOOLHELP.DLL** reads KRNL386's private tables (measured in M2, docs/KERNEL.md), so it will be rewritten when something needs it. In phase 1 nothing does: only Dr. Watson and Object Packager use it.
- **DPMI:** only the INT 31h calls that original modules or programs make themselves, as measured: so far the functions for faults, which GDI uses. WIN.COM, DOSX.EXE and the DPMI host they need are not used.

**Guest memory:**
- A fixed region below 4 GB is reserved, e.g. 64 MB at host `0x10000000`. That address is guest linear 0.
- Every descriptor base is `mem_base + guest_linear`, as in dosemu2. This is needed because `vm.mmap_min_addr` forbids mapping host page 0.
- The first megabyte holds only what programs can still see of the PC: the BIOS data (`__0040H`), the segments behind KERNEL's other fixed selectors, and `GlobalDosAlloc` blocks.

**Threads, input and timers (no preemptive scheduling; Win3.1 switches tasks itself):**
- **Two host threads.**
  - The guest thread runs all of Windows.
  - The main thread runs SDL: events, and presenting the screen with the mouse pointer.
  - So the window never freezes, whatever the guest does. The threads share an input queue and the surface.
- **The timer is part of the API.**
  - SYSTEM.DRV's `CreateSystemTimer` callbacks must fire asynchronously, as the hardware timer interrupt made them fire, even while a program loops without calling anything. USER relies on them for `WM_TIMER`.
  - A `timer_create` signal on the guest thread (`SIGEV_THREAD_ID`), at each tick of a PC's clock (18.2 a second), breaks into native guest code.
  - The guest then receives a simulated interrupt: due callbacks run, then **the same task** resumes.
- **Interrupt delivery** (timer callbacks and input events alike):
  - Delivered only when the guest's virtual IF = 1 and no host call is in progress.
  - Otherwise it stays pending until `STI`, the next trap or an idle call.
- **Idle:** when no task can run, KERNEL's scheduler blocks the guest thread until input arrives or the next timer is due.

**Drivers:**
- Each neo3x driver is a built-in module, made in memory at the start like KERNEL (decided at M4; the first plan had the installer generate driver files). No file is generated, and SYSTEM.INI stays untouched. Its exports have the same names and ordinals as the original driver, and each export is just a trap stub: `INT E0h` + `dw id`. docs/DRIVERS.md has the details.
- On the host, each id is served by a C++ function that reads the Pascal arguments from SS:SP, returns its result in DX:AX, and performs the `RETF n` itself.
- The names and ordinals come from neo3x's own tables.
- The display driver's resources (OEM bitmaps, cursors, icons) are read from the user's VGA.DRV **when Windows starts**, so no Microsoft files ever ship with neo3x.

**Display:**
- A 24-bit true-colour device: no palette and no dithering in phase 1.
- Default size 1024×768, configurable (`--size`).
- The screen's pixels live in the host's memory, where no program can reach them; the host presents them with SDL. The mouse pointer is added to the picture that is shown.
- The capabilities are those of the original VGA driver (polylines, scanlines, rectangles, raster fonts), so GDI simulates curves and polygons itself and rasterizes TrueType.

## Repo layout (CMake, C++20, SDL2, nasm; Python 3 installer)

- `COPYING` (GPL-2.0), `NOTICE` (credits for adapted code)
- `setup/`: `neo3x_setup.py` (CLI), `media.py` (detects image set, contents folder or installed folder), `fat.py` (mtools), `freedos.py` (boot floppies), `shh.py` (SETUP.SHH writer), `qemu.py`, `toolkit.py` and `toolkit.json` (the FreeDOS files, pinned by URL and SHA-256)
- `src/cpu/`: `bridge.S`, `native_cpu.cpp` (enter/leave 16-bit PM, signals, virtual IF), `ldt.cpp`, `memory.cpp` (guest linear space), `guest.cpp` (trap stubs, the dispatch to C++, and calls from C++ into the guest); see docs/CPU.md
- `src/kernel/`: `kernel.cpp` (the module, its table of names and ordinals, faults), `exports.h` (C++ functions as exports), `ne_builder.cpp` (KERNEL's own image), `loader.cpp` (NE modules, imports, segments), `module_functions.cpp`, `global_heap.cpp`, `memory.cpp` (the Global functions), `local_heap.cpp`, `selector.cpp`, `task.cpp` (tasks and the scheduler), `file.cpp`, `resource.cpp`, `profile.cpp` (.INI files), `atom.cpp`, `strings.cpp`, `system.cpp`, `windows.cpp` (the start of GDI, USER and the shell, and the calls into USER), `interrupts.cpp` (which interrupt goes where), `messages.cpp` (what the user is told when something goes wrong)
- `src/dos/`: `dos.cpp` (INT 21h), `files.cpp` (host folder as C:, 8.3 names, case-insensitive)
- `src/drivers/`: `drivers.cpp` (the clock, and when USER's functions are called), `system.cpp` (timers), `keyboard.cpp`, `keyboard_layout.cpp` (US layout), `mouse.cpp`, `input.cpp` (keys and movements on their way from the host), `absent.cpp` (SOUND, COMM: "not present"), `timer.cpp` (MMSYSTEM's clock); DISPLAY: `display.cpp` (the device, colours, pens and brushes, the pointer), `drawing.cpp` (areas, lines, pixels), `text.cpp`, `dib.cpp`, `raster.cpp` (ROP3, the VGA's colours), `surface.cpp` (the screen or a bitmap), `screen.cpp` (the pixels that the window shows)
- `src/host/`: `main.cpp` (the options: `neo3x --help`), `window.cpp` (SDL2), `input_script.cpp` (input and pictures for tests)
- `tests/`: `cpu/` (nasm fixtures), `kernel/` (Windows programs and what the original answered them; pictures are compared with the original's in the VM tests, so none is in git), `host/` (the window), `setup/`, `tools/`, `run_tests.py`
- Not in git: `dist/` (what people get: the program, the installer, the licenses; `make` fills it) and `build/` (compiled files; in `build/tmp/` virtual machines, test machines and logs, which `make clean` keeps)
- `docs/`: `ARCHITECTURE.md`, `INSTALLER.md`, `CPU.md` (the native CPU core), `KERNEL.md` (what USER, GDI and the programs need of KERNEL), `DRIVERS.md`

## Milestones

1. **M0 Repo and dev tooling:** `git init`, CMake skeleton, CI-less local `make test`, COPYING/NOTICE. Then set up the tools in "Dev tooling" below.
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
   - Boot to Program Manager. Go through the essential tools listed in Context.
   - Exit Windows quits the host cleanly. INI and group changes persist in `drive_c`.
   - Done: sessions with the essential tools show and save the same on neo3x as on the original (docs/INVARIANTS.md, M6). What a
     program does wrong is shown in USER's boxes and, in more detail, on the standard error output.

## Dev tooling (text-first, token-saving tools)

Rule for all of them: return **text** (OCR, logs, register bundles) rather than images, and use a screenshot only when a human or a vision check really needs one.

1. **code-graph index of neo3x** (`semantic_code_search`, `similar`, `get_call_graph`), so existing code is found and reused without reading files whole.
2. **Own text-first reference-VM tool:** `tools/refvm.py` (CLI), plus a thin stdio MCP wrapper `tools/refvm_mcp.py` registered project-scoped. It shares `setup/qemu.py` with the installer.
   - `launch`: boots the installer's kept disk image under QEMU TCG with QMP, a serial port and optionally a gdbstub; AUTOEXEC starts `WIN /S`.
   - `type` / `keys`: QMP `send-key`.
   - `screen_text`: QMP screendump → tesseract text.
   - `wait_for_text`, `serial`: new serial-log text.
   - `snapshot save/load`.
   - `int_trace`: QEMU `-d int` log filtered to INT 21h/2Fh/31h with AX and the other registers, which records the answers DOSX gives Win3.1.
3. **kmcp** (devasz/kmcp, MIT, Rust; QMP + gdbstub + serial).
   - Read its source before building it; `cargo build --release`; `claude mcp add kmcp -- <path>/target/release/kmcp`.
   - Run without `--unsafe`: read-only registers and memory, breakpoints. It's for instruction-level questions about real Win3.1 in the reference VM.
4. **DOSBox-X MCP as a second reference.**
   - md0-code/DOSBoxXMCP is preferred: GPL-3.0, headless, guest memory and framebuffer, no desktop input. caiiiycuk/dosbox-x-mcp-server has no license file.
   - Install DOSBox-X and the server's companion hook; read the code first.
   - Mount the installer's extracted `drive_c` as C: and run `WIN /S`, to cross-check M3's answers and to get framebuffer text and pixels for M5/M6 comparisons.

Exit criterion for M0: `refvm.py launch` + `wait_for_text "Program Manager"` succeeds on the reference VM (after M1), and both third-party MCPs list their tools in `claude mcp list`.

## Risks to check first

1. ~~**Win3.1 Setup under FreeDOS, including Setup's Standard-mode Windows phase.**~~ Works (M1): FreeDOS 1.4, Setup's own XMS manager, two questions answered from the screen (docs/INSTALLER.md).
2. **USER and GDI on another KERNEL.** The project w16 reports that it works (docs/KERNEL.md, Prior work). Measured in M2: they read no task database, no module table and none of KERNEL's variables. They do depend on the layout of the local heap, on registers that KERNEL's functions leave alone, and on their `__GP` tables, which KERNEL has to consult when a pointer faults. All of these are published. What the measured session did not reach (errors, low memory, printing) stays a risk until M6.
3. ~~**How Linux reports #NP and #SS** and their error codes.~~ Settled (M2): SIGBUS, with the selector as the error code; the instruction can be run again (docs/CPU.md).
4. **PUSHF/POPF can't show the virtual IF.** Accepted, as DPMI hosts do.
5. **Some Win3.1 code may assume ≤ 8 bpp.** So far (M5) only Help, whose links are black then ("What looks different from a VGA" in docs/DRIVERS.md). Fallback: an 8-bit palette device.

## Verification

- `make test`:
  - nasm CPU fixtures run natively;
  - KERNEL and DOS test programs give the results recorded from the original KRNL386 in the reference VM;
  - timers (program `timers`): it creates a system timer, then spins on a flag that only the timer's function sets, making no calls; it must finish. The function is held back while the virtual IF is 0;
  - the display driver (ROP3, patterns, lines, text, DIBs): the programs draw on bitmaps, and the bits are those of the original driver.
- `make test-vm` also compares pictures of the whole screen with those of the original, pixel for pixel.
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
