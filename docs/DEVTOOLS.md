<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Development tools

Text in, text out: every tool here answers with text (screen text, logs,
register bundles) so a session spends few tokens. Take a screenshot only when
a person or a pixel comparison needs one.

What the tools leave behind (virtual machines, logs) goes to `build/tmp/`, which
`make clean` keeps; a machine for tests has its place there too. Everything else in
`build/` is compiled and can be made again.

## The reference VM: `tools/refvm.py` and the `refvm` MCP server

Real Windows 3.1 (or any DOS disk) under QEMU TCG, without a display. The
disk image is never written; `launch` puts a qcow2 layer over it in the run
folder (default `build/tmp/refvm`), which also keeps the snapshots.

    python3 -I tools/refvm.py launch --machine DIR   # a neo3x machine's reference VM
    python3 -I tools/refvm.py launch --disk REF.img [--floppy BOOT.img] [--gdb 1234]
    python3 -I tools/refvm.py wait 'Program Manager' --timeout 120
    python3 -I tools/refvm.py screen            # exact text in a text mode, OCR in graphics
    python3 -I tools/refvm.py keys 'alt-f r'    # combinations, space-separated
    python3 -I tools/refvm.py type 'winfile' --enter
    python3 -I tools/refvm.py serial            # new COM1 text
    python3 -I tools/refvm.py snapshot save desktop
    python3 -I tools/refvm.py int-trace start   # QEMU -d int, switched on at run time
    python3 -I tools/refvm.py int-trace read --vectors 21,31 --limit 50
    python3 -I tools/refvm.py quit

`int-trace` lists the protected-mode software interrupts the guest makes, with
their registers: what the original KRNL386 and the programs ask of DOS and of
the DPMI host. QEMU logs
interrupts only in protected mode, and only the entry; the answers come from
a breakpoint after the `INT` (kmcp, below) or from a fixture program.

The same tools are an MCP server (`tools/refvm_mcp.py`, registered in
`.mcp.json`; Claude Code asks once to approve it when it starts in this
folder): `launch`, `screen_text`, `wait_for_text`, `type_text`, `press_keys`,
`serial`, `snapshot`, `int_trace`, `status`, `quit`.

The reference VM of a machine is made by the installer (docs/INSTALLER.md):
`launch --machine DIR` boots it, and Windows 3.1 reaches Program Manager in
about 5 seconds. Any DOS boot floppy works too, e.g. a blank qcow2 disk plus
a boot floppy with `--boot a`.

## What Windows' modules use of KERNEL: `tools/w31probe.py`

Starts the reference VM of a machine twice: once to find out where the modules
are, then under a QEMU plugin (`tools/w31probe.c`, built by `make` when glib-2.0
and `qemu-plugin.h` are installed). It logs each call of a KERNEL function with its
registers, arguments and result, KERNEL's calls into the other modules, what
they read and write in the blocks KERNEL manages, and the instructions neo3x
has to serve. docs/KERNEL.md has the findings.

    python3 -I tools/w31probe.py map --machine DIR    # modules, segments, tasks
    python3 -I tools/w31probe.py run --machine DIR    # a session with eight programs, 90 seconds
    python3 -I tools/w31probe.py run --machine DIR --scenario FILE

The full log stays in `build/tmp/w31probe/log.txt`; `read_calls` in the tool reads it.
Windows gives out the same selectors at every start, which is what makes the two
runs fit together. KRNL386's own code is neither read nor logged.

## Programs on the original KERNEL: `tools/w31run.py`

Runs a Windows program on the original Windows 3.1 and prints what it wrote to
`C:\RESULT.TXT`. Each program is the shell of its own Windows session, so nothing else
runs, and a session takes a few seconds.

    python3 -I tools/w31run.py --machine DIR [--with LIBRARY.DLL] PROGRAM.EXE ...

A program can ask for keys and mouse movements: it writes a line such as `@press alt-f a`, `@type some text`,
`@click` or `@drag 100 50` to COM1 (`tests/kernel/ask.inc`; the tool's description has the commands). `@picture NAME` saves the
screen as a PPM file in the folder `--pictures` and then presses Esc (`tests/kernel/picture.inc`); `@wait 12` waits 1.2 seconds before
the next line. `tests/kernel/pictures.py` compares such a file with one of neo3x. With `run(..., system=)`, a
program gets files in place of those in `C:\WINDOWS\SYSTEM`, as `boot` does for GDI and USER. The programs come to the VM on a floppy; those
that do not fit on one, or are more than 15, run in other VMs beside the first.

**386 Enhanced mode:** `--enhanced`, with `--dos` and a boot floppy of MS-DOS 6.22. `tools/dosfloppy.py DISKS OUT.img` makes it from the user's own
setup disks (`NEO3X_DOS_DISKS` in `test.local.mk`). FreeDOS cannot run Windows in this mode: its kernel
of 2021 says "Unsupported MS-DOS version", and those of 2026 stop or return to DOS, each in its own way. The DOS of Windows 98 refuses a
Windows older than its own and halts.

**Disks:** `@disk NAME` puts NAME.img from the folder `--disks` into drive A:, `@disk none` takes it out, and `@disk back` has to come before the
program ends, because DOS goes on from the first one (`tests/kernel/drives.inc`). With `--dos BOOT.img`, a boot disk of Windows 98 (`NEO3X_DOS_FLOPPY` in
`test.local.mk`), Windows runs on MS-DOS 7.1 in place of FreeDOS. With `--cd IMAGE` or `--disks` it has a CD-ROM drive too, with
MSCDEX, for `@cd NAME`.
`tests/kernel/disks.py` makes such images. For DOS itself, this is the better original.

It needs KVM (`/dev/kvm`): **QEMU's own emulation does not check segment limits,** so
bad pointers get other answers there than on a processor. `refvm.py` and `w31probe.py`
use the emulation; do not trust them for faults.

The test programs are in `tests/kernel`: `ne.inc` builds an NE file with nasm alone,
`kernel.inc` calls KERNEL functions by name, `log.inc` writes the results. They must
write nothing that differs between two runs or two machines (selectors, addresses):
compare first, then write the difference. To add one:

1. write `tests/kernel/NAME.asm` and add it to `PROGRAMS` in `programs.py`;
2. run it on the original with `w31run.py`, twice, and keep the result as
   `expected/NAME.txt`. **An expected file only ever comes from the original**, never
   from neo3x;
3. `make test` compares neo3x with it; `make test-vm` measures the original for what has changed since (`tests/originals.py`).

**Sessions** use the programs of Windows as a person does, on the original and on neo3x: `tests/kernel/session.inc` has the words
for that, `SESSIONS` in `programs.py` the pictures to compare. Each picture closes a dialog that is open, because
of its Esc. A session does not know when a program is ready: it waits a fixed time (`PAUSE`), which is a third as long on neo3x (`QUICK`).

## The tests

| Command | What runs | When |
|---|---|---|
| `make test` | the fast tests: all `test_*.py` and the C++ tests | while working |
| `make check` | the lint and the fast tests, nothing skipped | before every commit; the hook does it |
| `make test-vm` | the tests against the original: all `vmtest_*.py` | |
| `make milestone` | all of it, nothing skipped | at the end of a milestone |
| `make milestone INSTALL=1` | also an installation of Windows from the user's disks (`InstallFromDisks`) | when the user wants it |
| `make record` | nothing: it throws away the recordings of the original | when they are in doubt |

`tests/run_tests.py` runs the Python tests side by side, each part in a process of its own. `--only NAME ...` runs single ones, by the last part of
their names, and `--times` says how long each took. The VM tests need the paths in `test.local.mk`, which make passes on.

**The original is recorded.** It always does the same, so `tests/originals.py` keeps what it answered and showed in `build/tmp/originals`, never in git
(the pictures show Microsoft's work). The next run measures again what depends on something that has changed: the test program, its files and disks, the
installed Windows, or the tool that runs it. An answer that is not as it should be is not kept, but left beside it as `NAME-not-good`. At most six
recordings are made at once, because the original never rests, and a busy PC disturbs it. The Windows for all this is installed once, and
again when something in `setup/` or the disks have changed; so a change of the installer is tried even without INSTALL=1.

**What depends on the time is never recorded.** `tests/vmtest_timing.py` runs it live on both, whenever a file of its list `WHEN_CHANGED` has changed since it
passed (`build/tmp/passed.json`):

| Program | What it looks at |
|---|---|
| `timers` | SYSTEM's timers: after how many ticks of the PC's clock a function is called, also while the program computes or has interrupts off |
| `waves` | sound: when a block is done, who is told and when, positions, pauses, loops |
| `records` | recording: when a buffer is full and given back |
| `tunes` | MIDI: when a block is done and who is told |
| `tells` | MCI: who is told when music ends, is stopped or closed |

`timers` only asks the original there, up to three times, since it is late by a tick now and then; neo3x has the same expected file in the fast tests. The
tests of the tools for the reference VM (`ReferencePc`, `vmtest_refvm.py`) also run only when these have changed.

## Running a program on neo3x

    dist/neo3x --machine DIR [--program 'C:\WINDOWS\NAME.EXE'] [options]

- `--headless` opens no window and uses no sound card; tests always use it or `--kernel-only`.
- `--sound FILE` writes what would be heard into a .WAV file, and `--microphone FILE` gives a program that records this sound.
- `--kernel-only` starts without GDI and USER, for programs that need only KERNEL, DOS and the
  drivers, such as most of those in `tests/kernel`.
- `--trace` writes each call of KERNEL and the drivers with its arguments, the place that called and
  the result; each call that a module makes of another one, such as USER, with the words on the stack; and each INT 21h with its
  registers. Without it, a fault and a library that refuses to start still show the last 16 calls of KERNEL and the drivers.
- `--input-script FILE` presses keys and moves the mouse: lines such as `keys 1E 9E`, `mouse 5 -3`,
  `pointer 100 50`, `buttons 1`. `idle` waits until Windows has nothing to do, `picture FILE` writes the screen
  as a PPM file, and `quit` ends neo3x. With `-` it reads them from the standard input as they come.
- `--move-memory` moves every block that may move before each allocation and spoils
  the old place, so that an address kept too long is found at once.

`build/neo3x` is the same program with its debugging symbols.

For errors in neo3x's own memory, a build with sanitizers. Their handlers must stay
out of the way of the guest's faults:

    cmake -S . -B build/asan -G Ninja -DCMAKE_BUILD_TYPE=Debug \
          -DCMAKE_CXX_FLAGS='-fsanitize=address,undefined' -DCMAKE_EXE_LINKER_FLAGS='-fsanitize=address,undefined'
    ASAN_OPTIONS=use_sigaltstack=0:handle_segv=0:handle_sigbus=0:handle_sigill=0:handle_sigfpe=0:detect_stack_use_after_return=0 \
        build/asan/neo3x --machine DIR --program ...

ASan warns once about `makecontext`; that is harmless.

## NE files: `tools/ne.py`

`tools/ne.py` reads NE files: exports, imports, segments, relocations.

## kmcp: instruction-level debugging of the reference VM

[devasz/kmcp](https://github.com/devasz/kmcp) (MIT, Rust), built from source
at `~/src/devtools/kmcp` after a review: it builds QEMU command lines itself
from validated options, connects only to the sockets of its own or an
attached VM, and is read-only unless started with `--unsafe` (we don't).
Registered for this project with local scope:

    claude mcp add --scope local kmcp -- ~/src/devtools/kmcp/target/release/kmcp

It launches only `qemu-system-x86_64` (which runs Windows 3.1 as well), or
attaches to a running QEMU: start the reference VM with `refvm.py launch
--gdb 1234`, then `vm_attach` kmcp to `tcp:127.0.0.1:1234` and the QMP socket
`build/tmp/refvm/qmp.sock`. Breakpoints after an `INT 21h`/`INT 31h` show the
answers DOSX gives.

## DOSBox-X MCP: a second reference

[md0-code/DOSBoxXMCP](https://github.com/md0-code/DOSBoxXMCP) (GPL-3.0), in
`~/src/devtools/DOSBoxXMCP` with its own virtualenv (`.venv`). It reads guest
memory with `process_vm_readv`, so it starts DOSBox-X itself (Yama
`ptrace_scope` 1 allows a parent to read its child). Its companion hook
(headless screen reads, exact frames, held keys, named states) needs a
DOSBox-X built with the patches in its `src/companion/`: built from the tag
`dosbox-x-v2026.07.02` at `~/src/devtools/dosbox-x`.

Use: mount the installer's `drive_c` as C:, run `WIN /S`, and compare KERNEL
and DOS answers, frames and pixels with neo3x.

`tools/w31s3.py` runs programs on the original Windows 3.1 with 256 colours, as
`tools/w31run.py` does in the reference VM with 16, and uses this DOSBox-X without
the MCP. It needs a display driver of S3 for Windows 3.1 (one .DRV, one .386 and one
.3GR file), which is not on Windows' own disks.

## Checking the code: `make lint`

`make lint` builds with compiler warnings as errors and runs `tools/lint.py`;
`make check`, and so every commit that changes more than documents, starts with it. It needs clang-tidy (Arch: `clang`)
and [ruff](https://docs.astral.sh/ruff/) (`ruff`), and takes about a minute on 16 threads.
One check alone: `python3 -I tools/lint.py cpp` (after a build).

`make fix` (about 15 seconds) corrects what needs no thought: missing and unused includes
and their order, unused Python imports, redundant code. Look at `git diff` afterwards:
where several headers provide a name (`std::size`), clang-tidy may accept or pick another
than you would. Likely bugs, unused functions and variables stay for a person. `make lint`
and `make check` only report; they never change a file.

| Check | Finds | Settings |
|---|---|---|
| `cpp` | missing and unused includes, unused symbols, likely bugs (clang-tidy); C++ files that CMakeLists.txt does not name; includes out of order | `.clang-tidy` |
| `uncalled` | C++ functions that nothing in neo3x calls | |
| `python` | unused imports and names, likely bugs (ruff) | `ruff.toml` |
| `rules` | files without an SPDX line or under another license; binary files (nothing of Microsoft's is text we would write) | |

- **Every file includes what it uses,** and not through another header. Order: the
  file's own header, system headers, neo3x's headers, each group by name.
- `make fix` looks at every file first and applies clang-tidy's exported fixes itself:
  `clang-tidy --fix` in parallel changes headers that other runs are reading, and
  `clang-apply-replacements` refuses several insertions in one place, or loses some
  removals with `--ignore-insert-conflict` (LLVM 23).
- POSIX names come from the `.h` header (`<signal.h>` for `sigaction`), those of `std::`
  from the C++ one. `siginfo_t` and `timer_t` are defined in glibc's private headers, so
  clang-tidy takes their public header for unused; `// IWYU pragma: keep` says otherwise.
- Headers are checked one by one as well, because clang-tidy looks at the includes of
  the file it is given only.
- `uncalled` builds neo3x once more in `build/lint`, without optimization and with a
  section for each function (`-ffunction-sections`, `--gc-sections`): a function that the
  linker drops is one that nothing calls. With optimization, functions that were inlined
  would look the same.
- A finding that is wrong gets `// NOLINT(check): reason` on its line, a check that is
  mostly wrong here goes on the list in `.clang-tidy`.
- Files that cannot hold a comment (JSON, the recorded output in `tests/kernel/expected/`)
  need no SPDX line.

## Copied code: `tools/check_duplicates.py`

Lists blocks of 70 tokens or more that appear twice in C/C++ and Python,
even with names and constants changed, and fails if there are any; `make
check` runs it as a test. It uses the duplicate detector of
[lizard](https://github.com/terryyin/lizard) (MIT), read and used from a
checkout at `~/src/devtools/lizard` (release 1.26.2) named by `NEO3X_LIZARD`
in test.local.mk. Assembly files are not checked.

    NEO3X_LIZARD=~/src/devtools/lizard python3 -I tools/check_duplicates.py

## code-graph: searching code by meaning

neo3x is indexed (`.code-graph/`, not in git): before writing a
function, `semantic_code_search` finds existing code that does the job and
`similar` lists the functions closest to one. After larger changes:
`code-graph-mcp incremental-index` in `~/src/neo3x`.
