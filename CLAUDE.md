<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# neo3x: rules for working here

These rules and the guarantees in docs/INVARIANTS.md are fixed. Only the
user changes them.

## Workflow

- Work one milestone of docs/PLAN.md at a time. Stop after each one,
  report, and wait for the user before starting the next.
- A milestone is finished only when tests cover what it delivered, its
  guarantees are listed in docs/INVARIANTS.md, each with the test that
  guards it, and `make milestone` passes: everything, also the VM tests, with
  no test skipped, except the installation test, unless INSTALL=1. The VM tests
  are run only then, not before other commits.
- Before every commit, run `make check`: the lint and the fast tests, with no
  test skipped. Commit only when it passes. The pre-commit hook in tools/hooks
  runs it (`git config core.hooksPath tools/hooks`); never bypass it. A
  commit that changes only documents, or other files that no test uses, needs no
  check: the hook has the list and sees it itself.
- Reuse before writing. Before adding a function, look for one that already
  does the job, in neo3x (code-graph `semantic_code_search`, `similar`); reuse it, or
  move it to a shared place and call it from both callers, instead of copying
  it. `make check` fails on copied blocks of 70 tokens or more
  (tools/check_duplicates.py), names and constants included.
- Never change, weaken, skip or delete a test or a guarantee to make a change
  pass. If one looks wrong, ask the user. Fixing a test's own mistake, with the
  guarantee unchanged, is allowed; say so in the commit.

## Rules

- No Microsoft files in the repository or in anything neo3x ships. What neo3x
  needs from Windows (such as the display driver's resources) is read from the
  user's own files when Windows starts.
- neo3x rewrites the core of Windows 3.1 and keeps the rest original. KERNEL
  (KRNL386), DOS and the drivers are neo3x's own code; USER, GDI, the other
  libraries and the applications run unmodified from the user's disks. (A
  library that only works on KRNL386's private tables, such as TOOLHELP, may
  be rewritten too; docs/ARCHITECTURE.md names each one.)
- neo3x runs Windows code directly on the processor, without CPU emulation.
  QEMU is only for the installer and the reference VM.
- Finding out how Windows works: published descriptions first, then behaviour
  in the reference VM, then disassembly for what is still open, limited to how
  USER, GDI and the programs use KERNEL. KRNL386 itself is never disassembled,
  and leaked Microsoft source is never used. Write down facts in our own
  words with their source (docs/KERNEL.md), never Microsoft code.
- The user's media are read-only. The installer copies from them; the
  reference VM writes to a qcow2 layer, never to the disk it was given.
- In an installed machine, neo3x itself changes no file of Windows, SYSTEM.INI
  included: its drivers are built in. Only the programs that run there, and
  Windows on their behalf, write files.
- GPL-2.0-or-later. Every file starts with an SPDX line.
- Code from another project (so far Neo98) is copied only from files under
  GPL-2.0-or-later or a permissive license compatible with it (MIT, BSD),
  never from files marked LicenseRef-Microsoft. An adapted file keeps its
  original copyright and SPDX lines, names its source file, says that it was
  changed for neo3x and when, and is listed in NOTICE.
- Linux on x86-64 only.
- Third-party code is read before it is built or run.
- Tools answer in text. Take screenshots only when a person or a pixel
  comparison needs one.
- Run Python with `python3 -I`.

## Commands

    make            build
    make test       fast tests
    make test-vm    tests against the original (paths in test.local.mk, not in git)
    make record     forgets what was recorded of the original for them
    make lint       checks the code: includes, unused code, likely bugs, these rules
    make fix        corrects the simple things that make lint finds
    make check      lint and the fast tests, nothing skipped: before every commit
    make milestone  everything, also the VM tests: at the end of a milestone;
                    INSTALL=1 adds the installation of Windows

Dev tools (reference VM, kmcp, DOSBox-X MCP, code-graph): docs/DEVTOOLS.md.
