# neo3x

Windows 3.1 on Linux x86-64 as an ordinary process.

neo3x keeps all of Windows 3.1 original — KRNL386, USER, GDI, Program
Manager, File Manager and the rest, from your own disks — and rewrites only
what sits underneath it: the DPMI host, DOS (INT 21h) and the hardware
drivers. The 16-bit protected-mode code runs directly on the processor.

It is the Windows 3.1 counterpart of [Neo98](https://github.com/horvath456/neo98)
and reuses parts of it.

**Status:** early. Phase 1 (an installer, then the desktop with Program
Manager, File Manager and the accessories, in Standard mode) is being built
milestone by milestone; see [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Building

Needs Linux on x86-64, CMake, Ninja, a C++20 compiler, nasm, SDL2 and
Unicorn; the installer needs Python 3, QEMU, mtools and tesseract.

    make          # build into build/
    make test     # build and run the tests

## License

GPL-2.0-or-later, see [COPYING](COPYING) and [NOTICE](NOTICE).
