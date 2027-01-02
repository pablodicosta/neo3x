<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# neo3x

Windows 3.1 on Linux x86-64 as an ordinary process.

neo3x rewrites the core of Windows 3.1: the kernel (KRNL386), DOS and the
hardware drivers. The rest stays original and comes from your own disks:
USER, GDI, Program Manager, File Manager and the other programs. Their
16-bit code runs directly on the processor, without emulation.

It takes ideas and some code from [Neo98](https://github.com/horvath456/neo98),
which runs Windows 98 programs on Linux; see [NOTICE](NOTICE).

**Status:** early. Phase 1 is done: an installer, and the desktop with Program
Manager, File Manager and the accessories. Phase 2, other people's programs, is at work
([docs/PLAN.md](docs/PLAN.md)).

## Building

Needs Linux on x86-64, make, CMake, Ninja, a C++20 compiler, nasm, pkg-config,
SDL2 and GLib (gio-2.0). The installer needs Python 3, QEMU, mtools, nasm and tesseract.

    make          # build; the result is in dist/
    make test     # build and run the fast tests (needs Python 3)
    make lint     # check the code (needs clang-tidy and ruff)
    make fix      # correct the simple things that make lint finds

The tests that compare neo3x with the original Windows need your own disks and
QEMU; see "For developers" below.

## Installing Windows 3.1

    python3 -I setup/neo3x_setup.py "path/to/the/Windows 3.1 disks"

Takes floppy images, a folder of them, or the disks' files, and runs Windows
Setup unattended on FreeDOS (downloaded once) in QEMU, in about a minute. An
installed WINDOWS folder works too: it is copied. It has to be Windows 3.1; 3.11
and Windows for Workgroups are refused.

The result is a machine folder, `~/.local/share/neo3x/machines/win31` unless
`--machine DIR` names another. Your disks are only read. See
[docs/INSTALLER.md](docs/INSTALLER.md).

## Starting it

    dist/neo3x --machine ~/.local/share/neo3x/machines/win31

opens a window with Program Manager. The folder's `drive_c` is Windows' drive C:.
`--size 800x600` gives another screen, and `--help` lists the options.
`--colors 256` gives one with a palette of 256 colours: many games of the time
want it, and change their colours while they run. Without it every pixel can have
any colour, which suits most other programs better.

Windows runs in 386 Enhanced mode, as it did on most PCs. `--standard` gives Standard mode, like `WIN /S`.

`C:\AUTOEXEC.BAT` and `C:\CONFIG.SYS` are there because setup programs want to change them. neo3x starts no DOS, and only takes
`PATH` and `SET` from the first one. Programs that ask for SHARE find it without any line: that is built in.

While the window is in front, Alt+Tab, Alt+F4, Ctrl+Esc and the like are for Windows. The Meta key and the mouse take you back to your desktop.

Leave Windows with File, Exit Windows. Closing the window is like switching the
PC off: what programs have not saved is lost.

Sound and music play through the host's sound system, and Sound Recorder records from
its microphone. MIDI music is made of simple tones, without real instruments. The first
joystick or gamepad that is connected is Windows' joystick.

## Floppies, CDs and folders

    dist/neo3x --machine DIR --floppy "folder with the disks' images"
    dist/neo3x --machine DIR --cd game.cue --drive E=/home/me/things

`--floppy` puts a disk into drive A:, an image or a folder. For a program on several disks, give the option several
times, or name the folder that has all images. When its setup asks for the next disk, click the **floppy in the bar
below Windows' screen** and choose it from the list, or drop the image on the window. There you can also choose other
images or folders, or take a disk out. The CD beside it does the same for CDs.

**Programs can write to floppies, and what they write goes into your image or folder.** Some setups put your name onto their first disk,
and File Manager can label, format and copy disks. To protect a disk, make the file or folder read-only (`chmod a-w disk1.img`): that is the
tab of a real one. Keep a copy of images that you want unchanged.

`--cd` is an .ISO image, a .CUE sheet, whose music plays too, or a folder; its drive is D:. `--drive` makes a folder of Linux
another drive, where programs can write too. A CD is never changed.

When a setup program wants to restart Windows, let it: neo3x's window stays open.

## The network

    dist/neo3x --machine DIR --network

lets programs use the network of your computer, and so the internet: browsers, mail, FTP, IRC. neo3x brings the WINSOCK.DLL
that they need; nothing has to be installed or set. Without the option they are told that the network is not ready.

Most web sites of today want encryption that the browsers of that time do not know. Pages with plain `http://` work.

**What works:** Program Manager, File Manager, Notepad, Write, Paintbrush,
Calculator, Clock, Cardfile, Calendar, Character Map, Control Panel, Solitaire,
Minesweeper, Object Packager, Dr. Watson, Sound Recorder, Media Player and Help. Some other programs
can be installed from their disks, and run, too.

**What does not, yet:** printing, serial ports, and the MS-DOS Prompt with DOS programs.

If a program fails, the terminal says more than its box: which program, where,
and what it did before. With `--trace` it shows every call.

## For developers

- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): how neo3x is built
- [docs/PLAN.md](docs/PLAN.md): what is done, and what comes next
- [docs/INVARIANTS.md](docs/INVARIANTS.md): what must always hold, and the tests for it
- [docs/DEVTOOLS.md](docs/DEVTOOLS.md): the tools, and running programs on the original Windows
- [docs/CPU.md](docs/CPU.md), [docs/KERNEL.md](docs/KERNEL.md), [docs/DRIVERS.md](docs/DRIVERS.md), [docs/WINSOCK.md](docs/WINSOCK.md):
  how the parts work, and what was measured on the original

## License

GPL-2.0-or-later, see [COPYING](COPYING) and [NOTICE](NOTICE).

neo3x is an independent project. It is not affiliated with Neo98, or with
Microsoft, which owns the Windows trademark. It contains no Microsoft code or
data: Windows 3.1 comes from the user's own disks.
