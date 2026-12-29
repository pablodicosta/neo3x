<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# neo3x architecture and phase 1 plan

## Context

Neo98 runs Windows 98 programs natively on Linux by rewriting the OS core. For Windows 3.x a more faithful route exists: in 3.1, KRNL386, USER.EXE and GDI.EXE are ordinary 16-bit modules on top of documented driver interfaces (the Windows 3.1 DDK) plus DPMI and DOS.

neo3x therefore keeps **all of Windows 3.1 original** and rewrites only what sits underneath it:
- the DPMI host;
- DOS (INT 21h);
- the hardware drivers.

This is closer to preservation goals than Neo98, because the only parts swapped are the drivers, and those differed from PC to PC anyway.

**Decisions:**
- Target Windows 3.1, running in **Standard mode**, so no WIN386/VxD layer is needed.
- Linux x86-64 only; Mac is out of scope.
- Native execution.
- New GPL-2.0-or-later repo at `~/src/neo3x`, reusing Neo98 code.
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
- seamless mode;
- host clipboard and file associations;
- Mac.

## Architecture

```
original (from the user's disks)   KRNL386.EXE  USER.EXE  GDI.EXE  PROGMAN/WINFILE/apps  fonts  COMMDLG/SHELL
---------------------------------------------------------------------------------------------------------------
neo3x 16-bit stubs (generated NE)  NEO3XDSP.DRV  NEO3XKBD.DRV  NEO3XMOU.DRV  NEO3XSYS.DRV  NEO3XSND.DRV  NEO3XCOM.DRV
neo3x host (C++, one process)      native 16-bit CPU | real-mode via Unicorn | DPMI 0.9 host | INT 21h/2Fh/BIOS HLE
                                   display rasterizer | keyboard/mouse/timer | SDL2 window + event loop
```

**Execution model:**
- Win3.1 is one cooperative guest thread.
- Protected-mode code runs **natively**: LDT descriptors via `modify_ldt`, ring 3.
- `INT n`, `CLI`/`STI` and `HLT`, plus #GP/#NP/#SS faults, arrive as signals. The host decodes them and either serves them itself (DPMI, DOS, driver calls) or passes them to the guest's DPMI exception handlers. #NP is required for Win3.1's discardable segments.
- The few real-mode instructions (KRNL386's MZ bootstrap before the DPMI mode switch) run in **Unicorn**, mapped over the same guest memory.

**Guest memory:**
- A fixed region below 4 GB is reserved, e.g. 64 MB at host `0x10000000`. That address is guest linear 0.
- Every descriptor base is `mem_base + guest_linear`, as in dosemu2. This is needed because `vm.mmap_min_addr` forbids mapping host page 0.

**Threads, input and timers (no preemptive scheduling; Win3.1 switches tasks itself):**
- **Two host threads.**
  - The guest thread runs all of Windows.
  - The main thread runs SDL: events, presenting the screen surface, and the host-drawn cursor.
  - So the window never freezes, whatever the guest does. The threads share an input queue and the surface.
- **The timer is part of the API.**
  - SYSTEM.DRV's `CreateSystemTimer` callbacks must fire asynchronously, as the hardware timer interrupt made them fire, even while a program loops without calling anything. USER relies on them for `WM_TIMER`.
  - A `timer_create` signal on the guest thread (Neo98's mechanism, `SIGEV_THREAD_ID`), armed at the shortest rate any caller asked for, breaks into native guest code.
  - The guest then receives a simulated interrupt: due callbacks run, then **the same task** resumes.
- **Interrupt delivery** (timer callbacks and input events alike):
  - Delivered only when the guest's virtual IF = 1 and no host call is in progress.
  - Otherwise it stays pending until `STI`, the next trap or an idle call.
- **Idle:** Win3.1's idle calls (INT 2Fh 1680h/1689h) block the guest thread until input arrives or the next timer is due.

**Drivers:**
- Each neo3x driver is a generated NE DLL. Its exports have the same names and ordinals as the original driver, and each export is just a trap stub: `INT E0h` + `dw id`.
- On the host, each id is served by a C++ function that reads the Pascal arguments from SS:SP, returns its result in DX:AX, and performs the `RETF n` itself.
- The export tables are read from the user's original VGA.DRV, KEYBOARD.DRV, MOUSE.DRV and SYSTEM.DRV.
- The display driver's resources (OEM bitmaps, cursors, icons) are copied from the user's VGA.DRV **at setup time**, so no Microsoft files ever ship with neo3x.

**Display:**
- A 24-bit true-colour device: no palette and no dithering in phase 1.
- Default size 1024×768, configurable.
- The screen surface lives in guest memory; the host presents it with SDL.
- Advertised capabilities stay minimal (polylines, scanlines, rectangles, raster fonts), so GDI simulates curves and polygons itself and rasterizes TrueType.

## Repo layout (`~/src/neo3x`, CMake, C++20, SDL2, Unicorn, nasm; Python 3 installer)

- `COPYING` (GPL-2.0, as in Neo98), `NOTICE` (lists the files adapted from horvath456/neo98)
- `setup/`: `neo3x_setup.py` (CLI), `media.py` (detects image set, contents folder or installed folder), `floppy.py` (mtools), `shh.py` (SETUP.SHH writer), `qemu.py`, `toolkit.json` (pinned QEMU, mtools and FreeDOS files with hashes), `freedos/` (licenses)
- `src/cpu/`: `bridge.S`, `native_cpu.cpp` (enter/leave 16-bit PM, signals, virtual IF), `ldt.cpp`, `realmode.cpp` (Unicorn), `memory.cpp` (guest linear space)
- `src/dpmi/`: `dpmi.cpp` (INT 31h 0000–000C, 0100–0102, 0200–0205, 0300–0305, 0400, 0500–0503, 0600–0703 no-ops, 0900–0902), `int2f.cpp` (1600h, 1680h, 1687h, 1689h, 168Ah → absent)
- `src/dos/`: `dos.cpp` (INT 21h), `files.cpp` (host folder as C:, 8.3 names, case-insensitive), `process.cpp` (PSP, environment, DOS memory arena), `bios.cpp` (INT 11h/12h/1Ah)
- `src/drivers/`: `display.cpp`, `raster.cpp` (ROP3, patterns, lines, text), `keyboard.cpp` (US layout), `mouse.cpp`, `system.cpp` (timers), `stubs.cpp` (SOUND, COMM: "not present")
- `tools/make_ne_driver.py`: generates the stub DLLs from `drivers/*.def` plus an original's entry table and resources
- `src/host/`: `main.cpp` (`neo3x --machine DIR [--headless --screenshot F --input-script F --trace]`), `window.cpp`, `loop.cpp`
- `tests/`: nasm fixtures, `run_tests.py`, golden images
- `docs/`: `ARCHITECTURE.md`, `BOOT.md`, `DRIVERS.md`

## Milestones

1. **M0 Repo and dev tooling:** `git init`, CMake skeleton, CI-less local `make test`, COPYING/NOTICE. Then set up the tools in "Dev tooling" below.
2. **M1 Installer:**
   - Find the media: image files, a folder of images, a folder of disk contents (`DISKn` folders or merged), or an installed folder (which is imported directly).
   - For disks: merge all disk contents into `C:\W31SETUP` on a new raw FAT16 disk image (mtools).
   - Write `SETUP.SHH` for unattended Setup: `SETUP /H:` with VGA, PS/2 mouse, US keyboard, `C:\WINDOWS`, no tutorial.
   - Boot FreeDOS (kernel, FreeCOM, HIMEMX) from a generated boot floppy in headless QEMU TCG. Reuse `qemu_args`, the monitor screendump and the serial milestones from Neo98.
   - `AUTOEXEC.BAT` runs Setup, then `ECHO NEO3X_SETUP_COMPLETE>COM1`.
   - Extract `C:\WINDOWS` into `<machine>/drive_c`, generate the neo3x drivers there, and patch `SYSTEM.INI [boot]` (display/keyboard/mouse/system/sound/comm.drv), keeping `SYSTEM.INI.ORIG`.
   - Keep the QEMU disk image as the **reference VM**: real Win3.1 under `WIN /S`, used to measure the answers neo3x must give.
3. **M2 CPU and DPMI core:**
   - Native 16-bit PM entry and exit, the signal path, the LDT, virtual IF, Unicorn real mode and the mode switch at INT 2Fh 1687h.
   - Exit criterion: nasm fixtures pass. They start in real mode, switch modes, allocate descriptors and memory, raise #GP and #NP into a 0203h handler, and exit through INT 21h 4Ch.
4. **M3 DOS and kernel boot:**
   - INT 21h subset: files, find first/next, directories, IOCTL basics, memory 48h/49h/4Ah, PSP/environment, version, vectors, date/time, drive info, 4Ch. Plus INT 2Fh and the BIOS bits.
   - Load KRNL386.EXE as a DOS program and run it.
   - Exit criterion: the trace shows KERNEL opening `SYSTEM.INI` and `system.drv`.
   - Measure the answers Standard mode (DOSX) gives in the reference VM, as Neo98 does for Win98 (`tools/test_dos_interrupts_win16_host.py`).
5. **M4 Driver framework, SYSTEM, KEYBOARD and MOUSE:**
   - The NE generator and the trap dispatch.
   - Timers:
     - SYSTEM.DRV entry points: CreateSystemTimer/KillSystemTimer, Enable/DisableSystemTimers, GetSystemMsecCount, InquireSystem.
     - The guest-thread timer signal and the simulated interrupt frame (push the flags and return address, call the callback, return through a host gate, restore).
     - A host thread also updates the BIOS tick count (0040:006C).
   - Keyboard: Enable/Disable with keybd_event injection, ToAscii, VkKeyScan, MapVirtualKey, OemToAnsi/AnsiToOem, GetKeyboardType.
   - Mouse: Inquire, Enable with mouse_event injection.
   - Exit criterion: GDI.EXE and USER.EXE load, and USER asks for the display driver.
6. **M5 Display driver:**
   - Enable/Disable and the GDIINFO, ColorInfo, RealizeObject (pens, solid/hatch/pattern brushes), BitBlt (all 256 ROP3, mono↔colour with text and background colours), Output (polyline, scanlines, rectangle, styled lines), ExtTextOut/StrBlt (FONTINFO glyphs, opaque, clipping), Pixel, ScanLR, EnumObj, EnumDFonts, Control, GetCharWidth, DIB functions (SetDIBitsToDevice, StretchDIBits, DeviceBitmapBits, CreateDIBitmap), and the cursor (SetCursor/MoveCursor/CheckCursor drawn by the host).
   - StretchBlt and SaveScreenBitmap answer "unsupported", so GDI and USER fall back.
   - Exit criterion: rasterizer golden tests pass, and Program Manager draws.
7. **M6 Desktop and apps:**
   - Boot to Program Manager. Go through the essential tools listed in Context.
   - Exit Windows quits the host cleanly. INI and group changes persist in `drive_c`.

## Dev tooling (text-first, token-saving tools)

Rule for all of them: return **text** (OCR, logs, register bundles) rather than images, and use a screenshot only when a human or a vision check really needs one.

1. **Neo98 reference, indexed.**
   - Full clone of horvath456/neo98 at `~/src/neo98` (read-only reference; the scratchpad copy may vanish).
   - Index it with the connected **code-graph MCP** (`project_map`, `semantic_code_search`, `get_call_graph`), so reused code is found without dumping files.
   - Index `~/src/neo3x` too, as it grows.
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
   - Mount the installer's extracted `drive_c` as C: and run `WIN /S`, to cross-check M3's DOS/DPMI answers and to get framebuffer text and pixels for M5/M6 comparisons.

Exit criterion for M0: `refvm.py launch` + `wait_for_text "Program Manager"` succeeds on the reference VM (after M1), and both third-party MCPs list their tools in `claude mcp list`.

## Reuse from Neo98 (horvath456/neo98, GPL-2.0-or-later; adapt, keep headers and credit)

- `tools/direct_bridge.S`, `tools/direct_bridge.h`, `tools/host_direct_cpu.inc`:
  - guest entry/exit, restoring the FS base in the signal wrapper;
  - sigaltstack, the SIGSEGV/SIGBUS/SIGILL/SIGFPE/SIGTRAP handling with `REG_TRAPNO`/`REG_ERR`;
  - `ClearDescriptor` (`modify_ldt` 0x11), `MapLow`, the preemption timer.
  - The Heaven's Gate fast path (`LearnGate16`) comes later, to replace trap stubs on hot calls.
- `src/win16_dos.cpp`, `src/ne_loader.cpp` (`Win16DosCall`), `docs/WIN16-INTERRUPTS.md`: INT 21h/2Fh/31h answers and NE parsing.
- `tools/setup_win98.py` (`qemu_args`, `capture_screen`, `monitor_reply`, milestones, `private_write`), `tools/setup_toolkit.py`/`.json` (pinned toolkit), `tools/win98_boot.py`, `tools/freedos_boot/`: the installer pipeline.
- `tools/neo98_linux.cpp` host loop, for the main thread only: drain SDL events, present at the refresh rate. The guest runs on its own thread instead of in turns.
- `tools/host_direct_cpu.inc` `Enter`/`Leave`, `timer_create` with `SIGEV_THREAD_ID`, and the signal's code-segment check (guest vs host code): the timer break-in.

## Risks to check first

1. **Win3.1 Setup under FreeDOS with HIMEMX, including Setup's Standard-mode Windows phase.** Fallback: accept a user-supplied MS-DOS boot floppy.
2. **Which kernel Standard mode loads on a 386** (expected: KRNL386), and what its bootstrap needs from DOSX. Trace this in the reference VM.
3. **How Linux reports #NP and #SS** (SIGBUS?) and their error codes. Needed for discarded segments; check in M2.
4. **PUSHF/POPF can't show the virtual IF.** Accepted, as in other DPMI hosts.
5. **Some Win3.1 code may assume ≤ 8 bpp.** Fallback: an 8-bit palette device.

## Verification

- `make test`:
  - nasm DPMI/DOS fixtures run natively;
  - NE generator round trip (re-parse the generated drivers, compare ordinals with the originals);
  - timer API fixture: a 16-bit test program creates a system timer, then spins on a flag that only its callback sets, making no calls; it must finish. A second fixture checks that a callback is held back while the virtual IF is 0;
  - rasterizer golden images (ROP3, patterns, lines, text).
- Installer: run on the user's 3.1 floppy set, on a folder holding the set, and on an installed folder. Check that `drive_c/WINDOWS` holds KRNL386.EXE, USER.EXE, GDI.EXE, PROGMAN.EXE, WINFILE.EXE and the neo3x drivers, and that `SYSTEM.INI [boot]` is patched.
- Headless boot:
  - `neo3x --machine M --headless --screenshot pm.png --exit-after-idle`;
  - the trace shows the module loads;
  - OCR (tesseract, as in Neo98's setup) finds "Program Manager".
- Input script:
  - File → Run `winfile`, then `notepad`;
  - type text and save it as `C:\TEST.TXT`;
  - check the file on the host.
- Tooling:
  - `refvm.py launch` + `wait_for_text "Program Manager"` + `screen_text` works on the reference VM;
  - `int_trace` produces INT 21h/31h lines while Win3.1 starts;
  - `kmcp` and the DOSBox-X MCP show their tools in `claude mcp list`;
  - code-graph `project_map` answers for `~/src/neo98`.
- Manual: the user opens every essential tool in the desktop window and compares with the reference VM.
