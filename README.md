# neo3x

Windows 3.1 on Linux x86-64 as an ordinary process.

neo3x keeps all of Windows 3.1 original — KRNL386, USER, GDI, Program
Manager, File Manager and the rest, from your own disks — and rewrites only
what sits underneath it: the DPMI host, DOS (INT 21h) and the hardware
drivers. The 16-bit protected-mode code runs directly on the processor.

It takes ideas and some code from [Neo98](https://github.com/horvath456/neo98),
which runs Windows 98 programs on Linux; see [NOTICE](NOTICE).

**Status:** early. Phase 1 (an installer, then the desktop with Program
Manager, File Manager and the accessories, in Standard mode) is being built
milestone by milestone; see [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Building

Needs Linux on x86-64, CMake, Ninja, a C++20 compiler, nasm, SDL2 and
Unicorn; the installer needs Python 3, QEMU, mtools, nasm and tesseract.

    make          # build into build/
    make test     # build and run the tests

## Installing Windows 3.1

    python3 -I setup/neo3x_setup.py "path/to/the/Windows 3.1 disks"

Takes floppy images, a folder of them, the disks' files, or an installed
WINDOWS folder; runs Windows Setup unattended on FreeDOS (downloaded once)
in QEMU, in about a minute. See [docs/INSTALLER.md](docs/INSTALLER.md).

## License

GPL-2.0-or-later, see [COPYING](COPYING) and [NOTICE](NOTICE).

neo3x is an independent project. It is not affiliated with Neo98, or with
Microsoft, which owns the Windows trademark. It contains no Microsoft code or
data: Windows 3.1 comes from the user's own disks.
