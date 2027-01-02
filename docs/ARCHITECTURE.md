<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# neo3x architecture

How neo3x is built, and why so. What it is to do next is in docs/PLAN.md, what it must always do in docs/INVARIANTS.md.

## What it is

neo3x runs Windows 3.1 natively on Linux by **rewriting its core**:
- **KERNEL** (KRNL386.EXE): the program loader, memory, tasks, files and settings;
- **DOS** (INT 21h), for the programs that call it directly;
- **the hardware drivers.**

Everything above the core stays original and comes from the user's disks: USER.EXE, GDI.EXE, the other libraries, the fonts and the programs.

**Why KERNEL is rewritten:**
- Nothing is emulated. KRNL386 starts as a real-mode DOS program, which a 64-bit Linux process can't run natively; without it there is no real mode, no CPU emulator, and no full DPMI host.
- neo3x itself loads programs, manages memory and switches tasks, instead of hosting a DOS machine that boots Windows.
- The size is known. The 99 modules and programs of an installed Windows 3.1 (VGA, no network) import 168 of KERNEL's entries, 7 of them constants; USER and GDI import 120. Three are used only by WINOLDAP.MOD, which runs DOS programs and is out of scope.

The approach and some code come from [Neo98](https://github.com/horvath456/neo98), which runs Windows 98 programs natively on Linux by rewriting the OS core; NOTICE lists what was adapted.

**Decisions:**
- Target Windows 3.1. Programs see **386 Enhanced mode**, or Standard mode with the option `--standard`. Linux has the place of WIN386 and its
  virtual device drivers; neo3x answers what programs ask of them (docs/KERNEL.md, "386 Enhanced mode").
- KERNEL, DOS and the drivers are neo3x's own; USER, GDI and the programs stay original.
- Linux x86-64 only.
- Native execution, no CPU emulation.
- GPL-2.0-or-later.

## How it works

```
original (from the user's disks)   USER.EXE  GDI.EXE  PROGMAN/WINFILE/apps  fonts  COMMDLG/SHELL
---------------------------------------------------------------------------------------------------------------
neo3x 16-bit stubs                 KERNEL  |  display, keyboard, mouse, system, timer, sound and comm drivers
neo3x host (C++, one process)      native 16-bit CPU | KERNEL: loader, memory, tasks, files | DOS: INT 21h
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
- **Files and settings:** directly on the host folder that is C:, with 8.3 names. The .INI functions work on a copy in memory and write the file in a thread of their own, so that Windows never waits for a busy disk.
- **Private interface:** USER and GDI also use undocumented KERNEL functions (`SetTaskQueue`, `SetTaskSignalProc`, `ExitKernel`, ...). Measured: they read no task database and no module table, but they depend on the layout of the local heap, on registers that KERNEL's functions leave alone, and on their `__GP` tables (docs/KERNEL.md). Those are KRNL386's; the rest is neo3x's own.
- **Its own data:** the lists of blocks, tasks, modules and files are in the host's memory, where no program can reach them. What has to be in a program's segment (local heap, atom table) is checked before KERNEL relies on it.
- **When a program fails:** USER's boxes, as on the original, and more detail on the standard error output: the place, the callers, and the last calls before it.
- **Sources:** the SDK and DDK documentation, published descriptions, GPL code from Neo98's own 16-bit KERNEL, and the behaviour measured in the reference VM. No Microsoft code is copied.
- **TOOLHELP.DLL** reads KRNL386's private tables (docs/KERNEL.md), so it does not work here. neo3x has its own, which takes the place of the file when a program loads it. Of Windows' own programs only Dr. Watson and Object Packager use it.
- **WINSOCK.DLL** is not part of Windows 3.1: it came with products for TCP/IP, which need a network card. neo3x has its own on Linux's sockets, for programs that use the network (docs/WINSOCK.md).
- **DPMI:** the INT 31h calls that original modules or programs make themselves: selectors, memory, vectors, functions for faults, and those interrupts of real mode that neo3x can answer in its place (docs/KERNEL.md). WIN.COM, DOSX.EXE and the DPMI host they need are not used.

**Guest memory:**
- A fixed region of 64 MB is reserved at host address `0x10000000`. That address is guest linear 0.
- Every descriptor base is `mem_base + guest_linear`, as in dosemu2. This is needed because `vm.mmap_min_addr` forbids mapping host page 0.
- The first megabyte holds only what programs can still see of the PC: the BIOS data (`__0040H`), what DOS keeps about the disk, the segments behind KERNEL's other fixed selectors, and `GlobalDosAlloc` blocks.

**Threads, input and timers (no preemptive scheduling; Win3.1 switches tasks itself):**
- **Two host threads do the work.**
  - The guest thread runs all of Windows.
  - The main thread runs SDL: events, and presenting the screen with the mouse pointer.
  - So the window never freezes, whatever the guest does. The threads share an input queue and the screen.
  - Three small ones wait most of the time: one writes .INI files, one ends neo3x at Ctrl-C and similar signals, one reads an input script. (Without a window, Windows runs in the main thread.)
- **The timer is part of the API.**
  - SYSTEM.DRV's `CreateSystemTimer` callbacks must fire asynchronously, as the hardware timer interrupt made them fire, even while a program loops without calling anything. USER relies on them for `WM_TIMER`.
  - A `timer_create` signal on the guest thread (`SIGEV_THREAD_ID`), at each tick of a PC's clock (18.2 a second), breaks into native guest code.
  - The guest then receives a simulated interrupt: due callbacks run, then **the same task** resumes.
- **Interrupt delivery** (timer callbacks and input events alike):
  - Delivered only when the guest's virtual IF = 1 and no host call is in progress.
  - Otherwise it stays pending until `STI`, the next trap or an idle call.
- **Idle:** when no task can run, KERNEL's scheduler blocks the guest thread until input arrives or the next timer is due.

**Drivers:**
- Each neo3x driver is a built-in module, made in memory at the start like KERNEL. No file is generated, and SYSTEM.INI stays untouched. Its exports have the same names and ordinals as the original driver, and each export is just a trap stub: `INT E0h` + `dw id`. docs/DRIVERS.md has the details.
- On the host, each id is served by a C++ function that reads the Pascal arguments from SS:SP, returns its result in DX:AX, and performs the `RETF n` itself.
- The names and ordinals come from neo3x's own tables.
- The display driver's resources (OEM bitmaps, cursors, icons) are read from the user's VGA.DRV **when Windows starts**, so no Microsoft files ever ship with neo3x.

**Display:**
- A 24-bit true-colour device, without a palette or dithering; or, with `--colors 256`, one with a palette of 256 colours, for programs that
  need it. Rows of pixels have one form for each, and everything else is shared.
- Default size 1024×768, configurable (`--size`).
- The screen's pixels live in the host's memory, where no program can reach them; the host presents them with SDL. The mouse pointer is added to the picture that is shown.
- The capabilities are those of the original VGA driver (polylines, scanlines, rectangles, raster fonts), so GDI simulates curves and polygons itself and rasterizes TrueType.

## Repo layout (CMake, C++20, SDL2, nasm; Python 3 installer)

- `COPYING` (GPL-2.0), `NOTICE` (credits for adapted code)
- `setup/`: `neo3x_setup.py` (CLI), `media.py` (detects image set, contents folder or installed folder), `fat.py` (mtools), `freedos.py` (boot floppies), `shh.py` (SETUP.SHH writer), `qemu.py`, `toolkit.py` and `toolkit.json` (the FreeDOS files, pinned by URL and SHA-256)
- `src/cpu/`: `bridge.S`, `native_cpu.cpp` (enter/leave 16-bit PM, signals, virtual IF), `ldt.cpp`, `memory.cpp` (guest linear space), `guest.cpp` (trap stubs, the dispatch to C++, and calls from C++ into the guest), `instruction.cpp` (how long an instruction is, for "Ignore"); see docs/CPU.md
- `src/kernel/`: `kernel.cpp` (the module, its table of names and ordinals, faults), `exports.h` (C++ functions as exports), `ne_builder.cpp` (KERNEL's own image), `loader.cpp` (NE modules, imports, segments), `own_loader.cpp` (programs that load themselves), `module_functions.cpp`, `global_heap.cpp`, `memory.cpp` (the Global functions), `local_heap.cpp`, `selector.cpp`, `dpmi.cpp` (INT 31h), `task.cpp` (tasks and the scheduler), `file.cpp`, `resource.cpp`, `profile.cpp` (.INI files), `atom.cpp`, `strings.cpp`, `system.cpp`, `toolhelp.cpp`, `toolhelp_insides.cpp`, `notices.cpp` and `catchers.cpp` (neo3x's own TOOLHELP.DLL), `windows.cpp` (the start of GDI, USER and the shell, and the calls into USER), `interrupts.cpp` (which interrupt goes where), `virtual_devices.cpp` (386 Enhanced mode: INT 2Fh and the functions of its drivers), `environment.cpp` (PATH and the variables of C:\AUTOEXEC.BAT), `messages.cpp` (what the user is told when something goes wrong), `call_log.cpp` (the last calls, for those messages)
- `src/dos/`: `dos.cpp` (INT 21h), `files.cpp` (the drives by their letters, 8.3 names), `disk.h` (what can be in a drive) with `host_folder.cpp` (a folder of the host, case-insensitive), `floppy_image.cpp` and `cd_image.cpp`, `sectors.cpp` (INT 25h, 26h and 13h, and 440Dh for tracks), `setup_batch.cpp` (what setup programs have done while Windows is down), `sharing.cpp` (files that are open twice, as VSHARE.386), `late_writer.cpp` (writes .INI files without holding up Windows)
- `src/drivers/`: `drivers.cpp` (the clock, and when USER's functions are called), `system.cpp` (timers), `keyboard.cpp`, `keyboard_layout.cpp` (US layout), `mouse.cpp`, `input.cpp` (keys and movements on their way from the host), `absent.cpp` (SOUND, COMM: "not present"), `timer.cpp` (MMSYSTEM's clock and timer events), `sound.cpp` (the module that MMSYSTEM loads for sound), `wave.cpp`, `wave_in.cpp`, `midi.cpp` and `joystick.cpp` (its devices), `sound_client.cpp` (whom they tell, and what they share); DISPLAY: `display.cpp` (the device, colours, pens and brushes, the pointer), `drawing.cpp` (areas, lines, pixels), `text.cpp`, `dib.cpp`, `palette.cpp` (the five functions for a palette), `raster.cpp` (ROP3, the VGA's colours, mixed and nearest colours, stretching), `surface.cpp` (the screen or a bitmap), `screen.cpp` (the pixels that the window shows)
- `src/sound/`: `player.cpp` (mixes all that is heard), `synth.cpp` (MIDI, from Neo98), `recorder.cpp`; they know nothing of Windows
- `src/winsock/`: WINSOCK.DLL. `winsock.cpp` (who uses it, waiting, messages), `sockets.cpp`, `names.cpp`, `network.cpp` (what it needs of the host); docs/WINSOCK.md
- `src/host/`: `main.cpp` (the options: `neo3x --help`), `window.cpp` (SDL2), `sound.cpp` (the sound card and the microphone), `status_bar.cpp` (the drives below Windows' screen; `canvas.cpp` draws it), `file_chooser.cpp` (the desktop's dialog), `disks.cpp` (the user's floppies and CDs, and which one is in), `input_script.cpp` (input and pictures for tests)
- `tools/`: the reference VM, the probe, the lint and other tools for development (docs/DEVTOOLS.md); `tools/hooks` has the pre-commit hook
- `tests/`: `cpu/` (nasm fixtures), `kernel/` (Windows programs and what the original answered them; pictures are compared with the original's in the VM tests, so none is in git), `sound/`, `host/` (the window), `setup/`, `tools/`, `originals.py` (what the original answered in the VM tests, recorded once), `run_tests.py`
- Not in git: `dist/` (what people get: the program, the installer, the licenses; `make` fills it) and `build/` (compiled files; in `build/tmp/` virtual machines, test machines and logs, which `make clean` keeps)
- `docs/`: `ARCHITECTURE.md`, `PLAN.md` (phases and milestones), `INVARIANTS.md` (what must always hold, and the tests for it), `INSTALLER.md`, `CPU.md` (the native CPU core), `KERNEL.md` (what USER, GDI and the programs need of KERNEL), `DRIVERS.md`, `WINSOCK.md`, `DEVTOOLS.md`
