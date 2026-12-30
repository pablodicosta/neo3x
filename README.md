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
Manager, File Manager and the accessories, in Standard mode. What comes next
is in [docs/PLAN.md](docs/PLAN.md), how it works in
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Building

Needs Linux on x86-64, CMake, Ninja, a C++20 compiler, nasm and SDL2; the
installer needs Python 3, QEMU, mtools, nasm and tesseract.

    make          # build; the result is in dist/
    make test     # build and run the tests
    make lint     # check the code (needs clang-tidy and ruff)
    make fix      # correct the simple things that make lint finds

## Installing Windows 3.1

    python3 -I setup/neo3x_setup.py "path/to/the/Windows 3.1 disks"

Takes floppy images, a folder of them, the disks' files, or an installed
WINDOWS folder; runs Windows Setup unattended on FreeDOS (downloaded once)
in QEMU, in about a minute. See [docs/INSTALLER.md](docs/INSTALLER.md).

## Starting it

    dist/neo3x --machine DIR

opens a window with Program Manager. DIR is the folder that the installer made; `--size 800x600` gives
another screen, and `--help` lists the options. Closing the window is like switching the PC off: leave
Windows with File, Exit Windows.

Program Manager, File Manager, Notepad, Write, Paintbrush, Calculator, Clock, Cardfile, Calendar, Character Map,
Control Panel, Solitaire, Minesweeper and Help work. There is no sound, no printer, no floppy drive and no MS-DOS Prompt yet.

If a program fails, the terminal says more than its box: which program, where, and what it did before. With `--trace` it
shows every call.

## License

GPL-2.0-or-later, see [COPYING](COPYING) and [NOTICE](NOTICE).

neo3x is an independent project. It is not affiliated with Neo98, or with
Microsoft, which owns the Windows trademark. It contains no Microsoft code or
data: Windows 3.1 comes from the user's own disks.
