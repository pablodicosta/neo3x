<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Guarantees

What neo3x must always do. Each line names the test that guards it. `make
check` runs the fast ones before every commit, `make milestone` also those
against the original (`vmtest_*.py`), at the end of a milestone; docs/DEVTOOLS.md,
"The tests", has the details. A milestone adds its lines when it is finished.
Only the user changes or removes a line, or weakens its test.

## In every milestone: KERNEL's own data

KERNEL never corrupts the data that it manages, and no program's mistake can reach what KERNEL keeps to itself. (A
program that attacks neo3x could: it is not a sandbox, docs/CPU.md.) As in Windows 3.1, a part of its data has to be where
programs can reach it: KERNEL's words in the first 16 bytes of a data segment, the local heap and the atom table are in
the program's own segment, and GDI, USER and some programs change them on purpose (docs/KERNEL.md); module tables and
task databases have segments of their own. Tests without a file name are cases of `tests/cpu/test_cpu.cpp` and
`tests/kernel/test_kernel.cpp`.

| Guarantee | Test |
|---|---|
| KERNEL's lists of memory blocks, tasks, modules, open files and settings are in neo3x's own memory, and no segment that Windows gets reaches it | `segments_stay_inside`, `descriptors` |
| Two blocks of global memory never overlap, and the descriptor of each covers that block and nothing else | `global_heap_random`, `global_heap_moving` |
| KERNEL never overwrites its own data in a program's segment, wherever a heap begins, also at the start of the segment | `local_heap_random`, `local_heap_from_the_start`; programs `local` and `strings` |
| Not even when a program has damaged the heap or the atom table: KERNEL writes only through links that agree on both sides | `local_heap_damaged`; `tests/kernel/test_kernel.py` |
| Whatever a program's mistake does to its local heap or atom table, KERNEL's functions come to an end, write nothing outside that segment, and the damage is reported once, with the program and the place | `local_heap_damaged`; `tests/kernel/test_kernel.py` |

## M0: repository and dev tooling

| Guarantee | Test |
|---|---|
| `make` builds `neo3x` on Linux x86-64; `neo3x --version` prints `neo3x <version>` | ctest `neo3x_version` |
| `dist/` has the program, the installer and the licenses, both work from there, and nothing else is in it | `tests/tools/test_dist.py` |
| `make clean` removes what was compiled and `dist/`, and keeps `build/tmp/` | `tests/tools/test_dist.py` |
| `make test` runs every `test_*.py` under tests/; `make milestone` also runs every `vmtest_*.py`; it and `make check` fail if any test is skipped | `make milestone` itself |
| The tests run side by side, each once; what the original answers and shows in them is recorded, and measured again only when the test, its files, the Windows or the tool that runs it has changed, or after `make record`; timers and sound are never recorded, but run live on both when something of them has changed | `tests/tools/test_run_tests.py`, `tests/tools/test_originals.py` |
| `make milestone` leaves out the installer's own tests, and INSTALL=1 adds them (decided by the user, 2027-01-02); those of the tools for the reference VM run when these have changed | `tests/tools/test_run_tests.py` |
| `make check` and `make milestone` go through all their parts, also after one that failed, and list at the end what failed | `tests/tools/test_run_checks.py` |
| The pre-commit hook leaves out the checks only for a commit that changes nothing but files that no test uses: `docs/`, `.md` and a few more by name | `tests/tools/test_pre_commit.py` |
| QEMU's interrupt log becomes a list of INT calls with their registers: only the vectors asked for, software interrupts unless told otherwise | `tests/setup/test_qemu.py` IntLog |
| Characters and key combinations become QEMU key names; characters with no key are refused | `tests/setup/test_qemu.py` Keys |
| Text-mode screens decode as code page 437 | `tests/setup/test_qemu.py` TextMode |
| The refvm MCP server answers `initialize` (with the client's protocol version), `tools/list` (every tool with a schema), `tools/call`, and gives an error for an unknown tool; notifications get no reply | `tests/tools/test_refvm_mcp.py` |
| The reference VM boots a DOS floppy; reads a text-mode screen exactly, without OCR; presses keys, types and waits for text; saves, lists and restores snapshots; starts and stops interrupt tracing; reports status; quits | `tests/vmtest_refvm.py` |
| The MCP server drives the same running VM (status, screen text) | `tests/vmtest_refvm.py` |
| Neither the disk nor the floppy given to the reference VM is ever written | `tests/vmtest_refvm.py` |
| `make lint` finds files without an SPDX line, binary files, unused and missing includes, unused names, functions that nothing calls and likely bugs; `make fix` corrects the simple ones and leaves code alone that does not compile | `tests/tools/test_lint.py` |
| `make lint` looks at a C++ file again when it, a header of the project that it uses, the settings or the compiler has changed since it was found clean | `tests/tools/test_lint.py` |
| No block of 70 tokens or more appears twice in src/, setup/, tools/ or tests/, even with other names or constants; the detector finds such copies across files | `tests/tools/test_check_duplicates.py` |

## M1: installer

| Guarantee | Test |
|---|---|
| From the Windows 3.1 floppy images (a folder of them), the installer runs Setup unattended and makes a machine: `drive_c/WINDOWS` with every file of `REQUIRED` and the four program groups, `reference/disk.img` and `reference/boot.img`, `machine.json`, `setup.log` | `tests/vmtest_setup.py` |
| The user's media are never written | `tests/vmtest_setup.py`, `tests/setup/test_media.py` |
| The reference VM of a machine starts Windows 3.1 to Program Manager (`refvm launch --machine`), and its interrupt trace shows INT 21h and INT 31h calls; its disk is never written | `tests/vmtest_setup.py` |
| An installed WINDOWS folder is imported unchanged, and starts | `tests/vmtest_setup.py` |
| Media are found as image files, a folder of images, one folder per disk or one merged folder, whatever the case of the names; files that differ between disks, a missing disk (named) and versions other than 3.1, also of an installed folder, are refused | `tests/setup/test_media.py` |
| The disk has one FAT16 partition at sector 63 with a correct CHS partition entry; files go in and out unchanged; floppies keep their boot code | `tests/setup/test_fat.py` |
| Downloads are used only with the pinned SHA-256, and only once; FreeDOS comes from the pinned URLs unless another source is given (a base URL or a local folder), which must have the same files | `tests/setup/test_toolkit.py` |
| The two Setup questions are answered from their OCR text; error screens are recognized; SETUP.SHH selects VGA, PS/2 mouse, no network, no tutorial, exit to DOS | `tests/setup/test_neo3x_setup.py` |
| A machine folder in use is never overwritten | `tests/setup/test_neo3x_setup.py` |

## M2: native CPU core, and what the originals need of KERNEL

Tests without a file name are cases of `tests/cpu/test_cpu.cpp` (ctest `cpu_tests`).

| Guarantee | Test |
|---|---|
| 16-bit code in several segments runs directly on the processor, calls C++ functions through stubs and gets their results; C++ calls 16-bit functions, also while it serves a call | `calls` |
| Touching a segment that is not present asks the host for it, and the instruction runs again; for data, far calls, returns and the stack; without an answer it is reported | `not_present_segments`, `not_present_stack`, `not_present_unserved` |
| Faults are reported with the place and the reason, and never end the process: general protection, writing to code, bad selectors, division by zero, invalid instructions, the stack's end, port access, a call of a stub that does not exist | `general_protection`, `write_to_code`, `bad_selector`, `divide_by_zero`, `invalid_instruction`, `stack_segment_limit`, `port_access`, `unknown_stub` |
| Interrupts reach C++ with their number and registers | `software_interrupts` |
| `CLI` and `STI` change the guest's own interrupt flag, not the processor's | `interrupt_flag` |
| 16-bit code cannot make Linux system calls with INT 80h | `no_linux_calls` |
| The selector 0040h, which code may use without asking, is reported as a fault with that number, so that KERNEL can serve it (M4) | `bios_data_selector` |
| A call out of 16-bit code and back takes far less than 100 microseconds | `speed` |
| No segment can reach outside the guest's memory; a freed selector is not usable | `segments_stay_inside`, `freed_selector`, `descriptors` |
| Another thread can break into 16-bit code at any moment, also one that never calls anything, and no break is lost | `break_in`, `break_before_run`, `break_races` |
| Floating point works, and the guest's state is kept apart from the host's | `floating_point` |
| Code that sets the alignment flag goes on | `alignment_flag` |
| A crash in neo3x's own code is not taken for one of the guest's | `host_crash` |
| NE files are read correctly: segments, exports by number and name, relocations, imports | `tests/tools/test_ne.py` |
| The probe of the reference VM names modules, segments and tasks correctly, and adds up calls, instructions and accesses | `tests/tools/test_w31probe.py` |

## M3: KERNEL and DOS

The programs are in `tests/kernel` (NE files built from the .asm sources there). What each of `PROGRAMS` in
`programs.py` wrote on the original KRNL386 is in `tests/kernel/expected`, and comes only from there. A few others run
only on neo3x, for what the original does not do, such as neo3x's own messages. Tests without a file name are cases of
`tests/kernel/test_kernel.cpp` (ctest `kernel_tests`).

| Guarantee | Test |
|---|---|
| Every program that has a file in `expected` writes on neo3x exactly what it wrote on the original KRNL386, line for line | `tests/kernel/test_kernel.py` |
| That still holds when every block of memory that may move does so before each allocation | `tests/kernel/test_kernel.py` |
| The recorded answers are what KRNL386 gives, on a Windows 3.1 installed for the test; each is measured when its program changes | `tests/vmtest_setup.py` |
| The start of a program: registers, PSP, environment, command line, task database, version | program `start` |
| Global memory: allocate, resize, lock, fix, move, discard, blocks of more than 64 KB, selectors, DOS memory | `memory` |
| The local heap, with its layout in the program's own segment: blocks, handle table, growing, shrinking, LocalNotify | `local` |
| Strings, atoms, pointer checks, Catch and Throw, SwitchStackTo, small system functions | `strings`, `small` |
| Files by INT 21h, OpenFile and the _l functions, 8.3 names, find, attributes, news to FileCDR; DOS's dates from its first day on | `files`, `times` |
| .INI files: reading, writing, deleting, lists of keys, what the file looks like after | `settings` |
| Libraries: load, start, WEP, imports by name and number, segments loaded on demand and discarded, error codes | `modules` |
| Resources: find, load, share, discard and load again, a program's own handler | `resource` |
| Tasks: start, take turns, events, priorities, locking, signals at the end, instances that share a module | `tasks` |
| A program that ends may let others run and end meanwhile: its signal function is on its own stack; it is not counted any more, and the last one gets no signal | `leaves` |
| Bad handles and pointers give KERNEL's error values, K327 ends the function that was called, the coprocessor fixups | `errors` |
| A fault in a place that a `__GP` table guards goes on where the table says; any other ends at most the task it is in ("Ignore": M6) | `faults` |
| Ending Windows calls every library's WEP(1) and no task's signal function | `ending` |
| Under random use a global block keeps its contents, and does not move while it is locked or fixed | `global_heap_random`, `global_heap_moving` |
| Full memory throws out the discardable block that was used longest ago, never a locked one, and then refuses | `global_heap_full` |
| Under random use the local heap's lists stay whole and the contents intact, and it refuses when 64 KB are full | `local_heap_random` |
| No DOS name leads out of drive_c; names are found whatever their case; names that DOS cannot have are not shown | `file_names`, `files_of_the_host` |
| A program that cannot be started, or that waits for something that cannot come, ends neo3x with exit code 1 and a reason | `tests/kernel/test_kernel.py` |
| Messages say in words what happened: which file is missing and where it was looked for (the path on Linux too), why a file is refused, which library or function is not there, and for a fault the program, the file and the place | `tests/kernel/test_kernel.py` |

## M4: drivers, and the start of USER and GDI

Programs are in `tests/kernel`, as for M3: their expected lines come only from the original. Each also runs with
all memory moving. Tests without a file name are cases of `tests/cpu/test_cpu.cpp` (ctest `cpu_tests`).

| Guarantee | Test |
|---|---|
| A break waits while the guest has interrupts off and comes after `STI`; a break asked for after a time comes then, not before, and once | `break_after_sti`, `break_after_a_time` |
| A timer's function is called while the program loops without calling anything, never while interrupts are off, on its own stack; the program finds every register and flag as it was | program `timers` |
| Timers: periods in whole ticks, handles, eight at most, disabled and enabled, one that removes itself or takes too long; a timer wakes a waiting task | program `timers` |
| The selector 0040h, used without asking, reaches the BIOS data by `MOV`, `POP`, `LES` and `LDS`, and the ticks are counted there | program `timers` |
| KEYBOARD's tables and conversions for every key and character: ToAscii, VkKeyScan, OemKeyScan, MapVirtualKey, GetKeyNameText, ANSI and OEM | program `keys` |
| Keys and mouse movements reach the functions that USER gives, with the original's codes: Shift, Num Lock and the number pad, extended keys, Pause, Print Screen, buttons | program `input` |
| The BIOS' byte 0040:0017 shows Shift, Ctrl, Alt and the locks as the original driver keeps them, also after ToAscii | programs `input` and `keys` |
| COMM and the functions of SOUND for voices answer as without a device; the drivers are found under their module and file names | program `devices` |
| What KERNEL calls in USER and when: order of the start, FinalUserInit, SignalProc 40h and 80h, UserYield, GetFreeSystemResources, IsUserIdle, ExitWindows | program `boot` |
| A program's function for processor faults (INT 31h 0202h, 0203h) gets the original's frame, and can go on elsewhere or give the fault on | program `exceptn` |
| The original GDI and USER of an installed Windows 3.1 start up to where USER asks for the display driver, and call the same functions of KERNEL in the same order from the same places as on KRNL386 | `tests/vmtest_setup.py` |
| When every task waits, neo3x waits for a timer or input, and ends with the reason only when neither can come | `tests/kernel/test_kernel.py`, programs `timers` and `boot` |
| If several libraries are missing, there is a box for each, as on the original, and the terminal lists them all with the file that needs each | program `boxes`, `tests/kernel/test_kernel.py` |
| A missing part of Windows and a wrong line of an input script are reported with the reason and the place | `tests/kernel/test_kernel.py` |
| The tools give a program of the reference VM the input it asks for, and its own files in `C:\WINDOWS\SYSTEM` for its session only | `tests/tools/test_w31run.py`, `tests/vmtest_setup.py` |

## M5: the display driver and the window

Programs are in `tests/kernel`, as for M3 and M4. Tests without a file name are cases of
`tests/host/test_window.cpp` (ctest `window_tests`), which uses SDL's display without a monitor.

| Guarantee | Test |
|---|---|
| At 640x480, what GDI and USER draw (shapes, bitmaps, text, regions), Program Manager with its menu and groups, Calculator, Control Panel, Character Map and Minesweeper are the same as on the original with VGA.DRV, pixel for pixel, in the VGA's colours; also with all memory moving | `tests/vmtest_setup.py`, programs `draws` and `desktop` |
| GDI and USER make the same first 1,650 calls of KERNEL from the same places as on KRNL386, beyond the display driver's start, until USER converts the first icon | `tests/vmtest_setup.py` |
| Colours, brushes, hatches and patterns become the original's bits on a monochrome bitmap | program `colors` |
| BitBlt: all 256 raster operations, any place in a byte, monochrome to colour and back, overlapping; where the source has no pixels, the target stays as it is | program `blits` |
| Lines of every style, direction and slope, mixing, clipping, the lines of an area, Pixel, ScanLR | program `lines` |
| Text: places, clipping, backgrounds, bold, and the ways to widen a line | program `letters` |
| Device-independent bitmaps: all formats, in and out, in parts, compressed | program `dibs` |
| KERNEL's functions leave in CX, DX and ES what the original leaves there | program `results` |
| Resources that come with the module get to the function from SetResourceHandler at their first use, once | program `handler` |
| Keys arrive as a PC's scan codes by their place on the keyboard; those that are down are released when the window loses the focus | `keys`, `focus` |
| While Alt or Ctrl is down the desktop's shortcuts are for Windows, such as Alt+Tab; at all other times the desktop has them | `shortcuts` |
| The mouse arrives as places on the screen, never outside it, and buttons | `mouse` |
| Closing the window ends neo3x whatever Windows does, as soon as changed settings are written (M6); without a display neo3x says why it cannot open a window | `closing`, `no_display` |
| DISPLAY's functions are neo3x's own, and its resources those of the file that `display.drv=` names; none without that file | `tests/kernel/test_kernel.py` |
| The screen has the size of `--size`, 1024x768 without it; other sizes than 640x480 to 4096x4096 are refused with the reason | `tests/kernel/test_kernel.py` |
| An input script can wait until Windows rests, write a picture of the screen and end neo3x; a picture that cannot be written is reported | `tests/kernel/test_kernel.py` |

## M6: the desktop and its programs

Sessions are programs in `tests/kernel` that use the programs of Windows as a person does. `tests/vmtest_setup.py` runs them on the
original and on neo3x, there also with all memory moving, and compares every picture, pixel for pixel, and the files that were
saved. Left out are only places that cannot be the same: colours that 16 colours have to be mixed for, the drives, folders
and free space of the disk, and a blinking caret (`SESSIONS` in `programs.py`). A dark colour or a grey that Windows inverts
counts as the same when each shows what its own way of inverting gives (`INVERTED` in `pictures.py`).

| Guarantee | Test |
|---|---|
| Notepad, Write, Cardfile and Calendar: typing, marking, the clipboard, saving, opening again; the files are the same as on the original | session `writing` |
| Paintbrush: shapes, filling, text, saving with 16 colours, opening again | session `painting` |
| Clock, and Solitaire with the same cards for the same time | session `games` |
| All dialogs of Control Panel; changed colours, country and wallpaper are shown and are in WIN.INI | session `panel` |
| File Manager: folders, copying, renaming, deleting; Program Manager: Run, a new group and program, which are there when it starts again | session `folders` |
| A program that ends while it is starting, for which USER shows no box, does not just vanish: the one that started it shows the box | `tests/kernel/test_kernel.py` |
| A program that fails gets USER's boxes as on the original, and with "Ignore" it goes on; so do FatalAppExit, FatalExit, a division by zero, a missing library and a call of a function that does not exist | session `trouble`; programs `boxes` and `ignore` |
| neo3x doesn't use the processor while a system modal box is open, such as one for an error, though USER asks for input without end then | `tests/vmtest_setup.py` |
| Which instructions "Ignore" can skip, and how long they are | program `ignore`; `tests/cpu/test_cpu.cpp` (`skippable_instructions`) |
| Exit Windows in Program Manager ends neo3x with exit code 0, and what was changed there is on the disk for the next start | `tests/vmtest_setup.py` |
| A start of Windows and Exit Windows, with nothing changed in between, leave every file as it was; an .INI file whose text stays the same is not written | `tests/vmtest_setup.py` |
| Changing a setting does not wait for the disk; whoever uses the file waits until it is complete, and so does the end of neo3x: Exit Windows, closing the window, `quit` in an input script, Ctrl-C and the signals that end programs | `tests/kernel/test_kernel.cpp` (`writing_later`), `tests/kernel/test_kernel.py` |
| What a program writes into an .INI file itself is not lost: KERNEL reads the file again | program `settings` |
| DOS: the code page and the drives of a network, for Windows Setup | program `files` |
| DOS: the disk's label and parameters, a clock that programs can set, also through the BIOS's ticks, without changing the host's; what is left in AX | programs `drive` and `files` |
| Once a program sets the BIOS's ticks, the time is what they say, also when the host was too busy for ticks before | `tests/kernel/test_kernel.cpp` (`time_from_ticks`) |
| Functions that get a far pointer load its segment | program `modules` |
| The usage count of a library in its WEP, and for USER after it | programs `modules` and `boot` |
| Mouse trails: the escape's answers and WIN.INI are the original's; the trail follows the pointer, and goes when it rests | program `trails`; `tests/host/test_window.cpp` (`trail`) |
| When something fails, neo3x says what, in which program and where, who called, and the last calls before it | `tests/kernel/test_kernel.py` |
| An argument that USER or GDI refuses is reported with the function, the value and the caller | `tests/kernel/test_kernel.py`, `tests/vmtest_setup.py` |
| `--trace` also shows calls between modules, and INT 21h with registers and file names | `tests/kernel/test_kernel.py` |

## M7: TOOLHELP, and the rest of KERNEL

Programs and sessions are in `tests/kernel`, as before. Those of TOOLHELP run on the original with the original's TOOLHELP.DLL, and on neo3x
with neo3x's own.

| Guarantee | Test |
|---|---|
| neo3x's own TOOLHELP.DLL has every function of the original's, and takes its place in whatever folder a program finds it | `tests/kernel/test_kernel.py` |
| Modules and tasks, one by one and as lists | program `lookups` |
| Blocks of global memory: whose they are, what is in them, their list, and the general numbers | program `blocks` |
| The blocks of a local heap; reading and writing any segment, never outside it | program `insides` |
| Who called whom; a waiting task goes on where TaskSetCSIP or TaskSwitch says | program `stacks` |
| What is told of segments, libraries and tasks, in which order and as which task | program `notices` |
| A program gets the faults of all programs, on their stack and with their registers, but none that Windows expects; it can go on elsewhere, pass them on or end the program | program `catches` |
| Window classes, and the kinds of objects in GDI's heap | program `classes` |
| Dr. Watson: his boxes, his questions, and his log of a fault | session `watson` |
| Object Packager: a file becomes a package in Write, and opens from there, by the menu and by a double click | sessions `packages`, `unpack` |
| A program finds its command line as the one that started it wrote it, whatever length that says; InitTask ends it at the line's end | program `tail` |
| What a program puts on the clipboard stays when the program ends | session `packages`; program `blocks` |
| Data that a program made code in place stays code, and runs, when its block moves or gets another size | program `turned` |
| INT 31h: selectors, memory, vectors, and interrupts of real mode that neo3x can answer in its place | program `dpmi` |
| A segment that a program makes itself ends with the guest's memory at the latest, also when its limit counts pages | program `dpmi`; `tests/cpu/test_cpu.cpp` (`segments_stay_inside`) |
| Programs that load themselves: their loader is called as on the original, for the start, for each segment and for a second instance; an error of it is reported | program `selves` |
| DebugBreak, SwapRecording, NetBIOSCall, and a program's own function for INT 3 | program `small` |
| The beginning of exported functions gets the data segment that the export asks for; PatchCodeHandle | program `exported` |
| Data that is stored in short form is unfolded | program `folded` |
| Keys and mouse movements that come before Windows takes them wait for it | `tests/kernel/test_kernel.py` |

## M8: 256 colours

`--colors 256` gives a screen with a palette; without it the screen is as before. Two originals say what is right: a display driver of S3 in
DOSBox-X, and Microsoft's driver for the VGA (docs/DRIVERS.md).

| Guarantee | Test |
|---|---|
| What the display driver answers and draws with 256 colours is, line by line, as from one of the two; the exceptions are listed by number in tests/kernel/programs.py | programs `mixed`, `colors`, `blits`, `lines`, `letters` |
| What S3's driver answers is what is recorded | `tests/vmtest_setup.py` |
| Every pixel that GDI draws is as from one of the two | program `draws` |
| The nearest of the 20 colours that never change, and the dots of which the others are mixed | program `mixed` |
| A program's palette: where its colours go, animation without a changed pixel, a second palette behind and in front, all colours but black and white | program `palette` |
| Bitmaps with 1, 4, 8 and 24 bits a pixel go in, out, and to the screen, with colours and with numbers of a palette | program `bits` |
| Stretched bitmaps show the pixels that GDI chooses, on both kinds of screen, and keep the colours that never change | programs `scaled`, `bits` |
| The desktop and the programs of Windows look and work as on the original, on both kinds of screen | program `desktop`; all sessions |
| Programs run on the original with S3's driver, with their keys and exact pictures | `tests/tools/test_w31s3.py`, `tests/vmtest_setup.py` |

## M9: sound

MMSYSTEM and all above it are the original's; the drivers below are neo3x's own. The original that says what is right has a Sound Blaster and an Ad Lib
card, with the drivers from Windows' own disks.

| Guarantee | Test |
|---|---|
| Wave output: results, errors, flags, positions, who is told what and when, pause, loops, reset, sounds from files | program `waves` |
| A block is reported only when it has been heard to its end; the position is then the end | program `waves`, `tests/sound/test_sound.cpp` |
| What programs play reaches the host sample by sample, without a gap between blocks | `tests/sound/test_sound.cpp`, `tests/vmtest_timing.py` |
| Recording: results, errors, flags, who is told; buffers are filled one after the other with what the microphone hears, and nothing is lost | program `records`, `tests/vmtest_timing.py` |
| The microphone is open only while a program records | `tests/sound/test_sound.cpp` |
| MIDI output, to the device and through the MIDI Mapper as Setup leaves it: results, errors, who is told | program `tunes` |
| Notes have their pitch and end; the drums are on channel 10, or on 16 in the MIDI Mapper's simple version of a tune | `tests/sound/test_sound.cpp` |
| Sound Recorder and Media Player play .WAV and .MID files and look as on the original; Control Panel shows what it shows with a sound card | sessions `sounding`, `panel` |
| What MCI tells a program about music that is closed or stopped while it plays, is started again, or comes to its end | program `tells` |
| The volume of a device can be asked for and changed without opening it, stays when it is opened, and is what one hears | program `volumes`, `tests/sound/test_sound.cpp` |
| The joystick: not connected, in the middle, and where it is, with its buttons | program `sticks` |
| A gamepad is that joystick: its stick or its cross, and its buttons in their order | `tests/host/test_window.cpp` |
| Memory that a program allocated is the program's for every function that takes a module's handle; a window keeps a procedure made there when a library or another program goes | programs `owners`, `classes` |
| No file of Windows is changed for this: neo3x answers for the lines that SYSTEM.INI does not have | `tests/vmtest_setup.py` |

## M10: drives

The original that says what is right runs on MS-DOS with MSCDEX, from the user's own boot disk of Windows 98 (docs/KERNEL.md, "Drives and their disks").

| Guarantee | Test |
|---|---|
| Drive A: with a disk, with another one, with none, and with one that is write-protected: what DOS, KERNEL and the BIOS answer | program `floppies` |
| A CD-ROM drive with a CD and without one: what MSCDEX, DOS, KERNEL and the drive itself answer | program `cds` |
| The boxes for an empty drive, a protected disk and a missing file look as on the original; Retry works when the disk is in, and Cancel gives the same errors | session `nodisk` |
| File Manager shows the drives, their labels, folders, details and sizes as on the original, also after a change of the disk | session `diskbar` |
| Images of floppies from 160 KB to 2.88 MB are read, also those that do not say how large they are; damaged ones end nothing and hang nothing | `tests/kernel/test_kernel.py` |
| CDs are read from .ISO files, from raw sectors in all their forms, from CUE sheets with one or several files, and from folders | `tests/kernel/test_kernel.py` |
| **Nothing is ever written to a CD, neither an image nor a folder, or to a floppy whose image or folder is read-only on the host** (until 2027-01-01 to no floppy at all; changed by the user) | `tests/kernel/test_kernel.py`, `tests/kernel/test_kernel.cpp` (`drives`, `images of floppies`), `tests/vmtest_setup.py` |
| Folders of the host are more hard disks (`--drive`): programs write there; each drive has its own current directory | `tests/kernel/test_kernel.cpp` (`drives`), `tests/kernel/test_kernel.py` |
| A file that a program has open stays readable when the disk is changed | `tests/kernel/test_kernel.cpp` (`drives`) |
| The bar below Windows' screen shows what is in the drives; its list changes the disk, takes it out, or asks for others with the desktop's own dialog; several come in the order of their names | `tests/host/test_status_bar.cpp`, `tests/host/test_window.cpp` |
| A file or folder that is dropped on the window goes into its drive; one that is no disk is refused with the reason, and the drives stay as they are | `tests/host/test_window.cpp` |
| Windows gets no part of a click on the bar, and keeps the mouse for what began in Windows | `tests/host/test_window.cpp` |
| The bar's letters are read from the user's own Windows; a damaged font file is refused, and then the bar has only its icons | `tests/host/test_status_bar.cpp` |
| MCI plays the tracks of a CD with the original's driver: lengths, places, states, who is told at the end; the right sound reaches the host | program `albums`, `tests/vmtest_setup.py` |
| The player: from here to there, waiting and going on, loudness; it stops when the CD is taken out | `tests/sound/test_sound.cpp` |
| Windows starts again when a program asks for it, in the same process; a program of DOS that should run in between is named | program `restarts` |
| What setup programs of Microsoft's toolkit leave to do while Windows is down is done | program `again` |
| A folder that is read-only is only marked, as in DOS | program `again` |
| Resources whose names are in a table of type 15 are found, as KRNL386 does it | program `named` |
| An option, a disk or a folder that cannot be used is refused at the start, with the reason | `tests/kernel/test_kernel.py` |
| The installer adds the driver for audio CDs, which Setup leaves on the disks | `tests/vmtest_setup.py` |

## M11: networking

The specification of Windows Sockets 1.1 says what is right (docs/WINSOCK.md). The tests use no other computer.

| Guarantee | Test |
|---|---|
| **No program uses the network without the option `--network`**: it is told that the network is not ready, and the user which program it was | `tests/kernel/test_kernel.py` |
| Every function of WINSOCK.DLL for sockets, options, addresses and names, and every error that a program can cause | program `sockets` |
| A call that waits lets the program's blocking hook run, can be cancelled there, and refuses other calls meanwhile | program `sockets` |
| WSAAsyncSelect: each event comes once, and again after the function that asks for it; closing is told after the data; a full queue loses no message | program `posts` |
| Names, services and protocols are looked up without waiting, with a message at the end; too little room and cancelling are told | program `posts` |
| WM_QUIT ends a call that waits, and the program still gets it | program `posts` |
| A file comes from a web server whole, by its name, with calls that wait and with messages, also with the original USER | program `fetch`, `tests/kernel/test_kernel.py`, `tests/vmtest_setup.py` |
| A program's stack begins where its file or its own loader says | programs `stacked`, `apart`, `selves` |
| Errors of the coprocessor are interrupt 75h; WIN87EM.DLL keeps them from programs that have turned them off, and makes room for more than 8 numbers | programs `latch`, `numbers` |
| A call that USER or GDI refuses leaves the caller's BP as it was, also behind a frame with the mark of a far call | program `errors` |
| A local heap is made in any memory, also over the rest of an old one, without a word about damage | program `heaps` |
| A program can ask to read more than its block holds, if the file has not more than that | program `reads` |
| Functions that DOS does not have answer as on the original, so that programs see that there are no long names for files | program `notdos` |
| Programs can read the size of the memory from the PC's clock chip | program `ports` |
| A resource of more than 64 KB keeps its handle when it is read, thrown out and read again | program `large` |
| No program can free the tables of libraries and tasks, and take neo3x down with them | `tests/kernel/test_kernel.py` |
| Libraries that use each other go in the original's order, each WEP finds what the original's finds, and a mistake in one ends only that WEP | program `layers` |
| A program that `--program` names finds the files beside it | `tests/kernel/test_kernel.py` |

## M12: 386 Enhanced mode

Both modes have the original in the same mode as their measure (docs/KERNEL.md, "386 Enhanced mode"). For Standard mode there are only the fast
tests; the VM tests are for Enhanced mode, the usual one (decided by the user, 2027-01-01).

| Guarantee | Test |
|---|---|
| **Windows runs in 386 Enhanced mode, and with the option `--standard` in Standard mode** | `tests/kernel/test_kernel.py` |
| All test programs give the same as on the original, in each of the modes; in Enhanced mode also while all memory moves | `tests/kernel/test_kernel.py`; for Enhanced mode also `tests/vmtest_setup.py` |
| In Enhanced mode, what Windows' own programs show and save is the same as on the original in that mode | `tests/vmtest_setup.py` |
| A program finds out the mode and the version in every way that there is, and which virtual device drivers have functions for it | program `whatmode` |
| A virtual device driver that is not there is told as such; one that is there refuses the functions that neo3x does not have, and the terminal names them | programs `whatmode`, `host386`, `tests/kernel/test_kernel.py` |
| The clock of Enhanced mode goes on, and its two counts agree | program `whatmode` |
| INT 31h answers as in Enhanced mode, also for functions that nobody knows | programs `dpmi`, `host386` |
| A block of up to 16 MB less 64 KB can be had, and no larger one | program `mem386` |
| In Enhanced mode GlobalCompact(-1) throws out code too, also that of its caller, which comes back when it is needed | program `mem386` |
| A program can ask whether DOS is at work, also from a timer's function | program `dosbusy` |
| TOOLHELP refuses a structure without its right size, and only MemManInfo takes any | program `toolsize` |
| **In Enhanced mode files that are open twice are watched over, always, as with Microsoft's VSHARE.386:** two opens go together exactly when they do there, in one program and in two, and nobody is asked | program `shares`, `tests/kernel/test_kernel.cpp` (`files open twice`) |
| Locks keep others from reading and writing, and end with the file or its program | program `shares` |
| No line switches that on or off, neither in C:\AUTOEXEC.BAT nor in SYSTEM.INI; in Standard mode everybody may open everything | `tests/kernel/test_kernel.py` |
| Programs for Windows 2 find their libraries, which end in .EXE, and newer ones only those that end in .DLL | `tests/kernel/test_kernel.py` |
| A program can read beyond the end of the environment, as setup programs do | programs `start`, `tasks` |
| PATH and the variables of C:\AUTOEXEC.BAT are those of Windows' programs, and the folders in PATH are searched; nothing else in that file has an effect | `tests/kernel/test_kernel.py` |
| A new machine has C:\AUTOEXEC.BAT, C:\CONFIG.SYS and C:\DOS\SHARE.EXE, which setup programs want to change or find; those that are there already stay | `tests/vmtest_setup.py`, `tests/setup/test_neo3x_setup.py` |
| A program can ask how a disk is divided and which kind it is | program `diskkind` |
| **Programs write to floppies as on the original:** files, folders, attributes and labels, until the disk or its root folder is full, and single sectors | program `writes` |
| Programs format, read and write whole tracks, by DOS and by the BIOS | program `tracks` |
| File Manager gives a floppy another label, formats it, and copies it to another one, which is then the same byte for byte | session `diskwork` |
| After all this an image is in order: its tables are the same, and each cluster belongs to one file | `tests/kernel/test_kernel.py` |
| What is written to a floppy is in the host's file at once; the same file is one disk, however often it is given; one that somebody else changed is read again; an image that was cut off can be read and written | `tests/kernel/test_kernel.cpp` (`images of floppies`) |
| A selector may be moved so far that its end is behind all memory | program `strings` |
