<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# neo3x plan

What neo3x is to do, and in which order. How it is built is in docs/ARCHITECTURE.md, what it must always do in
docs/INVARIANTS.md. Work goes one milestone at a time (CLAUDE.md).

## Phase 2: other people's programs

Windows' own programs work; now those that people installed on it (decided by the user, 2026-12-30). What many of them need
and neo3x did not have after phase 1: palettes, sound, more drives, TOOLHELP, DPMI calls, and a few functions of KERNEL.

7. **M7 TOOLHELP, and the rest of KERNEL:**
   - neo3x's own TOOLHELP.DLL (34 functions besides its WEP). The original reads KRNL386's private tables (docs/KERNEL.md, "TOOLHELP").
   - Its list of window classes comes from USER's own memory. The published descriptions say where it is, and the original agrees
     (docs/KERNEL.md), so nothing has to be disassembled for it.
   - The functions of KERNEL that programs import and neo3x does not have: DebugBreak (203), SwapRecording (204), NetBIOSCall (103) and
     PatchCodeHandle (110).
   - Programs that load themselves, as many multimedia programs of the time do: their first segment has a loader of their own, which KERNEL calls.
     Microsoft described it (docs/KERNEL.md).
   - The INT 31h (DPMI) calls that programs make themselves: selectors and memory. Those for real mode, which neo3x does not have, only
     where it can answer in its place.
   - Exit criterion: Object Packager and Dr. Watson work as on the original; test programs for TOOLHELP, INT 31h and a loader of their own
     give the same results as on the original. Only the list of the global heap differs, because the heap is neo3x's own: it has to agree
     with that heap.
   - Done: docs/INVARIANTS.md, M7. docs/KERNEL.md has what was measured, and the two points that were not.
8. **M8 256 colours:**
   - A second kind of screen with a palette, chosen when neo3x starts: palettes of programs, the system colours, palette animation.
   - What to compare with: an S3 driver for 256 colours in DOSBox-X, because QEMU has none of the cards that the 256-colour drivers on
     Windows' own disks are for. A short trial comes first.
   - Exit criterion: the drawing tests give what that driver gives; the desktop works in both kinds.
   - Done: docs/INVARIANTS.md, M8; `--colors 256`. docs/DRIVERS.md has how such a driver works, where S3's is wrong, and what is open for WinG
     (M20).
9. **M9 Sound:**
   - Timer events first (timeSetEvent), which playing MIDI files needs. Then wave output, MIDI, wave input and the joystick, as drivers for
     the original MMSYSTEM; sounds for events; the PC's speaker, for SOUND and MessageBeep.
   - SYSTEM.INI names no device for sound after Setup and stays as it is: neo3x answers as if its `wave=` and `midi=` lines were there.
   - MIDI is played by a synthesizer adapted from Neo98: simple tones, without a sound font.
   - Exit criterion: Sound Recorder and Media Player play .WAV and .MID files; what reaches the host is compared as data, not by ear.
   - Done: docs/INVARIANTS.md, M9. docs/DRIVERS.md, "Sound", has how the drivers work and what they are compared with. The instruments of MIDI are
     simple ones; a sound font could come later.
10. **M10 Drives:**
    - Folders and images of the host as more drives: a floppy drive whose disk can be changed while Windows runs, a CD-ROM drive (also its
      audio tracks, for MCI), and what programs ask to find them. So far DOS knows only drive C:.
    - The box for an empty drive, a bar below Windows' screen to change the disks (decided by the user, 2026-12-31; M15 makes it anew, with real
      widgets), and Windows starting again when a setup program asks for it.
    - Exit criterion: programs are installed from the images of their floppies, with changes of the disk, and one runs from the image of its CD.
    - Done: docs/INVARIANTS.md, M10. docs/KERNEL.md, "Drives and their disks" and "Windows starts again", has what was measured. Open: programs
      of DOS that a setup program wants between two starts of Windows are only named on the terminal (M18).
11. **M11 Networking:**
    - neo3x's own WINSOCK.DLL (Windows Sockets 1.1, a published specification) on the host's sockets. Windows 3.1 had none itself; it came with
      products for TCP/IP. No access to the network without the user's choice when neo3x starts.
    - Exit criterion: a test program resolves a name, connects, sends and receives, also with WSAAsyncSelect; a browser of the
      time shows a page from a server on the same computer.
    - Done: docs/INVARIANTS.md, M11. docs/WINSOCK.md has how it works, and where it had to choose. A browser of 1998 shows pages from this computer and from
      the internet. Two browsers and their setups found older mistakes, which are fixed and
      have tests: where a program's stack begins, errors of the coprocessor, in which order libraries go, the handles of resources of more than
      64 KB, functions that DOS does not have, reading into a block that just fits the file, the size of the memory from the clock chip, and BP
      after a call that USER or GDI refuses.
12. **M12 386 Enhanced mode** (added by the user, 2027-01-01):
    - Why now: Win32s needs it (M13), some programs refuse Standard mode, and M14 can then compare these parts together with all others.
    - On the original, WIN386 lies below Windows in this mode: virtual memory, several DOS programs at a time, and virtual device drivers (VxDs).
      In neo3x, Linux has that place. What is needed is what programs see of it: what KERNEL says about the mode, INT 2Fh 16xxh, the DPMI calls and
      the functions of KERNEL that do more there, and how much memory there is.
    - VxDs that a program brings cannot run: they are code for ring 0, where a Linux process never is. neo3x says that they
      are not there. One that a program of the list really needs gets a replacement of neo3x's own, which does its work on Linux, as WINSOCK.DLL
      does for the network.
    - First a trial: an original in Enhanced mode to measure. It runs in DOSBox-X (docs/DRIVERS.md, "256 colours: what to compare with"). To find
      out: whether the reference VM can do it too, with which DOS.
    - Both modes stay, as `WIN /S` and `WIN /3` on the original, and an option chooses. Enhanced mode is the usual one, unless it turns out to
      have a problem (decided by the user, 2027-01-01). All results of the test programs so far are from Standard mode, and stay as its tests.
    - Known already: some games ask KERNEL which mode Windows runs in, and want a 486 in Enhanced mode.
    - Exit criterion: the test programs give the same as on the original in Enhanced mode, a program that refuses Standard mode runs, and the
      sessions of phase 1 show and save the same as before.
    - Done: docs/INVARIANTS.md, M12; `--standard` for the other mode. docs/KERNEL.md, "386 Enhanced mode", has what differs, which is little. The
      trial: the reference VM runs the original in this mode, on MS-DOS 6.22 (docs/DEVTOOLS.md); FreeDOS cannot. A plug-in of an image editor and a
      game that refuse Standard mode run. Installing a dozen programs for a test machine found more, which is fixed and has tests: SHARE, which a
      word processor needs, libraries of programs for Windows 2, C:\AUTOEXEC.BAT and PATH, programs whose libraries start others, as the first
      program of Windows, and writing to floppies, with File Manager's commands to label, format and copy them (wanted by the user, 2027-01-01).
13. **M13 32-bit programs** (moved here by the user, 2027-01-01, because they need M12):
    - The programs that run on Windows 3.1 with Win32s: Microsoft's Win32s from the user's own files, which many of these programs bring, with
      neo3x in the place of its driver for Enhanced mode, W32S.386 (decided by the user, 2027-01-01).
    - Little is published about that driver. What helps: Wine has a replacement for it, whose source tells facts (LGPL, nothing is copied); Neo98
      runs 32-bit code beside 16-bit code, and its code can be adapted; and what Win32s asks of the driver is measured on the original.
    - Known already, from Wine: Win32s wants flat selectors with the base FFFF0000h, which Linux refuses. Wine gives them the base 0 and moves
      every address by 10000h.
    - Not now: functions of neo3x's own in the place of Win32s. Only if this way fails, or to run such programs without Microsoft's files.
    - 32-bit code can run directly on the processor, as the 16-bit code does.
    - Programs for Windows 95 and later are not meant.
    - Exit criterion: test programs give the same results as with Win32s on the original, and a small list of programs, fixed before the
      milestone starts, works.
14. **M14 Accuracy: where neo3x still differs from the original** (moved before the real programs and extended by the user, 2026-12-31):
    - Why now: what programs stumble over is often not a missing function, but a known one with a kind of argument that no test had. GetExePtr was
      in five test programs, and none asked about memory that a program had allocated (docs/KERNEL.md, "Whose memory it is").
    - First a debug mode, because the rest of this milestone and M20 use it. An option of neo3x writes a log into a file, and costs so little
      that a person can play a game with it. `--trace` stays for every single call; its tens of thousands of lines hide the one that matters.
      - The error handling of KERNEL, DOS, DPMI and the drivers logs each time that it refuses something, gives up, or answers "none": which
        function, with which arguments, who called it, and why.
      - An answer for a kind of argument that no test has compared with the original is marked as such.
      - Each line has the time and the program. A person can mark the moment in which something went wrong, with a key.
      - Around such a mark and before a fault, the log has all calls of the last moments, as `--trace` shows them.
      - A tool sums the log up: each finding once, how often, and which program had it first.
    - **What is compared: all that neo3x puts in the place of the original's** (decided by the user, 2026-12-31), one part after the other, each
      with a table of its own that says what was compared, against what, and what differs:

      | Part | Compared with |
      |---|---|
      | KERNEL, DOS (INT 21h), DPMI (INT 31h), TOOLHELP | the originals in the reference VM |
      | SYSTEM, KEYBOARD, MOUSE, TIMER, SOUND (which only beeps) | the originals in the reference VM |
      | DISPLAY: colours, pens and brushes, BitBlt, lines, text, DIBs, palettes, the pointer | the VGA's driver there; S3's in DOSBox-X for 256 colours |
      | Sound: wave output, recording, MIDI, timer events, MCI on top of them | the drivers for a Sound Blaster and an Ad Lib card there |
      | What has no original here: joystick, volume, recording that hears something | what the SDK and the DDK say |
      | COMM: neo3x has no serial ports | the original, when no port is open |

      USER, GDI, MMSYSTEM and the other libraries are the original's on both sides. Their functions are called too, because they reach neo3x's
      parts in the ways in which programs do.
    - What M12 and M13 brought is compared too, each in the mode that it belongs to.
    - For DOS the measure becomes MS-DOS 6.22, in place of FreeDOS, which answers some calls in its own way (docs/KERNEL.md, "386 Enhanced mode").
      Found already: three answers, and which functions leave the carry flag alone.
    - **1. Every function with every kind of input, on both systems, without a person.** About 25 kinds of handles, selectors and pointers: a
      program's own memory (fixed, moveable, shared, as code), freed, thrown out, a library's, another program's, a task, its queue and prefix,
      a module, an instance, a thunk, an alias, null, past the end, ... Every function that takes one is called with each of them, and the
      answers, registers and errors are compared. Program `owners` does this for five functions, and would have found GetExePtr's mistake.
      For the drivers the kinds are others: for DISPLAY bitmaps of each depth, the screen, areas that reach beyond source or target, clipping, all
      ROP3, each kind of pen, brush and font; for sound each format, length, flag, state of the device, and way of being told.
    - **2. What real sessions use.** `tools/w31probe.py` logs the calls of KERNEL with their answers on the original; it learns to do the same for
      DOS, DPMI and the drivers. From sessions with many programs comes a list of the pairs of a function and a kind of input that programs use.
      Those that no test has compared get a test, the most frequent ones first. The same list sets the marks in the log of the debug mode.
    - **3. Random arguments** and random orders of calls on both; every difference is a finding, and is made as short as possible.
    - **4. The documentation:** all functions that the original modules export and what the SDK, the DDK and the books say about them, against
      neo3x's.
    - Not: rare states of the computer, such as a full disk or too little memory (decided by the user, 2026-12-31).
    - All of this compares behaviour and published descriptions. Not: leaked source code of Windows, or disassembly of KRNL386 (CLAUDE.md).
    - Result: a list of the gaps in every part with their weight, and which are fixed when.
    - Exit criterion: with the mistake in GetExePtr put back, the log alone names it. In every part, all pairs of a function and a kind of input
      give the same on both, or the difference is in the list; and no pair from the sessions is without a test.

## Phase 3: for everyone

M16 to M19 and the menu bar of M15 were added by the user, 2026-12-30. M16 to M19 each begin with a trial, a measurement or a decision,
because they touch what neo3x is built on. The real programs come after them, as the test of all of it, and the AppImage last.

15. **M15 A menu bar, and a window for the settings:**
    - An assistant for the first start: choose the disks or an installed folder, watch Setup, start Windows.
    - The machines: make, choose, remove.
    - Real widgets of a toolkit, which has the window, with Windows' picture as one widget in it; SDL stays for sound and gamepads. Proposed: Qt 6
      (native on KDE, also without a screen for the tests). It is chosen when this milestone starts.
    - Two ways, and both are built as a trial, so that the user can try them and choose the better one (decided by the user, 2027-01-01): a menu
      bar as below, or everything in the bar below Windows' screen (the user's idea, 2026-12-31): a button that opens the menu, and the drives,
      sound and network beside it. Windows' programs have menus of their own at the top. In both cases what M10 drew by itself goes away:
      `status_bar.cpp`, `canvas.cpp` and, if the toolkit has its own dialog for files, `file_chooser.cpp`.
    - A menu bar in neo3x's window, after the example of Neo98's. In full screen it is hidden, and a key shows it.
      - File: open a program, settings, quit.
      - Edit: cut, copy, paste (with M16).
      - Machine: pause, also when the window is not in front; restart Windows; send Ctrl+Alt+Del; release the mouse; write a report of an
        error.
      - View: full screen, the picture at 1x or 2x, size and colours of the screen, seamless (with M16).
      - Drives: a disk image or folder as the floppy drive, a CD image or folder as the CD-ROM drive, a folder as another drive, eject.
      - Sound and Network: on or off.
      - Window: the windows that are open in Windows.
      - Help: about neo3x.
    - What Neo98 has for Windows 98 or the Mac only is left out: safe mode, taskbar, Dock, Wi-Fi. So are its game machines and saved states.
    - Exit criterion: everything that `--help` offers a user can be chosen without a terminal, and each entry of the menu has a test.
16. **M16 Seamless mode and the clipboard:**
    - The clipboard first, in the normal window too: text and pictures, from Linux to Windows and back.
    - Seamless mode: the desktop of Windows steps aside, and each program has a window of its own on the Linux desktop, with its title and
      icon in the task bar. It is moved, resized, minimized and closed from either side.
    - USER stays the original, and is asked for the windows, their places and their order. Neo98's code for the windows on X11 and Wayland can
      be adapted. A short trial first, of two ways to get the picture of a window:
      - What is visible of it on Windows' one screen, as Neo98 does it. What another window of Windows covers is not drawn, and comes when the
        window is brought to the front.
      - All of it, always. USER has no picture of a whole window: it draws on the screen, and only what is visible. But the screen is neo3x's
        own, so it can be much larger than what anyone sees, with the windows beside each other, where none covers another. To find out: what
        programs do on such a screen (maximize, menus, dialog boxes in the middle, dragging from one window to another), and what it costs.
    - Also in the trial: whether USER can be asked often enough, while a menu is open or a window is moved.
    - Exit criterion: the essential tools can be used in windows of their own, menus and dialog boxes included, and text and pictures are
      copied both ways between them and a Linux program.
17. **M17 Printing, to PDF:**
    - A printer that is always there and makes a PDF file in a folder of the user's. WIN.INI stays as it is: neo3x answers as if the printer
      were in it, as for sound in M9.
    - A trial decides between the PostScript driver on the user's own disks, whose output is converted, and a printer driver of neo3x's own.
      Text has to stay text in the PDF.
    - Exit criterion: Write, Notepad, Paintbrush and Cardfile print, with Print Manager on and off; pages, text and pictures are compared
      with what the original prints to a file.
18. **M18 MS-DOS programs, in DOSBox:**
    - The MS-DOS Prompt, DOS programs and .PIF files start DOSBox, with the same drives as Windows, in a window of its own. When the program
      ends, Windows is told, as WINOLDAP does it.
    - DOS programs need real mode, which neo3x does not have. So they are emulated, by DOSBox; Windows and its programs still run
      directly on the processor.
    - To decide: the DOSBox that is installed, or one that comes with neo3x. Text can be copied from and to the DOS window.
    - Exit criterion: the MS-DOS Prompt opens from Program Manager, a DOS program changes a file that a program of Windows then opens, and a
      DOS game runs.
19. **M19 Windows 3.11:**
    - The small update of 3.1 from the end of 1993: corrected versions of a few files, USER and KRNL386 among them, and no new features. It still
      has Standard mode. The installer refuses it so far.
    - First what its USER and GDI use of KERNEL that those of 3.1 do not, measured in the reference VM.
    - The File Manager of Windows for Workgroups 3.11, with its toolbar, takes the place of 3.11's own (decided by the user, 2026-12-30). neo3x
      does not ship it: the installer copies it from the user's disks of Windows for Workgroups while it makes the machine. Without them, 3.11
      keeps its own.
    - Tried on neo3x with 3.1 (2026-12-30): it starts, shows its toolbar and makes a folder. It needs its COMMCTRL.DLL and SCONFIG.DLL, and
      COMMCTRL imports a function that neo3x does not have, KERNEL 328. NETAPI.DLL is missing then, and it does without the network.
    - Exit criterion: 3.11 is installed from its own disks, and the sessions of phase 1 show and save the same as on its original; the File
      Manager with the toolbar copies, moves, renames and deletes files, and its toolbar can be changed.
20. **M20 Real programs** (moved behind the other milestones by the user, 2027-01-01):
    - The test of everything together: what the milestones before it test part by part is used here as a person does.
    - A small list, fixed before the milestone starts: office and graphics programs, and a few key games.
    - The games are chosen by how they work, one for each way, not by number: WinG, palette animation, mixed sounds (WaveMix), MIDI, video
      (MSVIDEO), full screen (DISPDIB), Visual Basic, a CD in the drive. First comes how each one works, then the test.
    - Known already, for WinG with 256 colours: it runs, and a game that uses it looks right. But in the test that it does at its first
      start, the pattern is right only at the beginning, and black with green dots from about 10 % on. With 24 bits it is right all
      the time. In that way of drawing it gives StretchDIBits a table of colours that nothing has filled (docs/DRIVERS.md).
    - Programs whose network library needs Enhanced mode on the original are tested here (decided by the user, 2027-01-01).
    - Each program gets a script that starts and uses it; what breaks is fixed, and becomes a test of its cause. A person plays the games.
    - All of them run in the debug mode of M14, also when a person plays, and each run keeps its log in a file. The logs are read even when a
      program seems to work: what was refused or never compared there is looked at.
    - The programs come from the user's own media and are not in the repository.
    - Exit criterion: all of the list work.
21. **M21 AppImage** (moved to the end by the user, 2027-01-02, for when everything works): one file that runs on common Linux distributions,
    with an entry for the application menu, made on this computer, for the user. Nothing is published for now (decided by the user, 2027-01-01).

## Without a phase yet

- File associations: a file opened on the Linux desktop starts its program in Windows.
- Serial ports and Terminal; printers other than the one of M17.
- Closing the window could ask Windows to exit in order, so that programs can save.

Not planned: Windows for Workgroups 3.11 (decided by the user, 2026-12-30). What it adds is mostly networking between computers and faster
access to files, which neo3x leaves to Linux anyway; to look at, there is little more than File Manager's toolbar, which comes with M19. It has
no Standard mode.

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
- seamless mode (each program in its own Linux window);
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
2. **USER and GDI on another KERNEL.** It works. Measured in M2: they read no task database, no module table and none of KERNEL's variables. They do depend on the layout of the local heap, on registers that KERNEL's functions leave alone, and on their `__GP` tables, which KERNEL has to consult when a pointer faults. All of these are published. Errors were measured in M6. Low memory and printing are still open.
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
