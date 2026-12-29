<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Development tools

Text in, text out: every tool here answers with text (screen text, logs,
register bundles) so a session spends few tokens. Take a screenshot only when
a person or a pixel comparison needs one.

## The reference VM: `tools/refvm.py` and the `refvm` MCP server

Real Windows 3.1 (or any DOS disk) under QEMU TCG, without a display. The
disk image is never written; `launch` puts a qcow2 layer over it in the run
folder (default `build/refvm`), which also keeps the snapshots.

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
their registers: what Windows asks of DOS and of the DPMI host. QEMU logs
interrupts only in protected mode, and only the entry; the answers come from
a breakpoint after the `INT` (kmcp, below) or from a fixture program.

The same tools are an MCP server (`tools/refvm_mcp.py`, registered in
`.mcp.json`; Claude Code asks once to approve it when it starts in this
folder): `launch`, `screen_text`, `wait_for_text`, `type_text`, `press_keys`,
`serial`, `snapshot`, `int_trace`, `status`, `quit`.

The disk image of the reference VM comes from the installer (M1). Until then
any DOS boot floppy works, e.g. a blank qcow2 disk plus a boot floppy with
`--boot a`.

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
`build/refvm/qmp.sock`. Breakpoints after an `INT 21h`/`INT 31h` show the
answers DOSX gives.

## DOSBox-X MCP: a second reference

[md0-code/DOSBoxXMCP](https://github.com/md0-code/DOSBoxXMCP) (GPL-3.0), in
`~/src/devtools/DOSBoxXMCP` with its own virtualenv (`.venv`). It reads guest
memory with `process_vm_readv`, so it starts DOSBox-X itself (Yama
`ptrace_scope` 1 allows a parent to read its child). Its companion hook
(headless screen reads, exact frames, held keys, named states) needs a
DOSBox-X built with the patches in its `src/companion/`: built from the tag
`dosbox-x-v2026.07.02` at `~/src/devtools/dosbox-x`.

Use: mount the installer's `drive_c` as C:, run `WIN /S`, and compare DOS and
DPMI answers, frames and pixels with neo3x.

## Copied code: `tools/check_duplicates.py`

Lists blocks of 70 tokens or more that appear twice in C/C++ and Python,
even with names and constants changed, and fails if there are any; `make
check` runs it as a test. It uses the duplicate detector of
[lizard](https://github.com/terryyin/lizard) (MIT), read and used from a
checkout at `~/src/devtools/lizard` (release 1.26.2) named by `NEO3X_LIZARD`
in test.local.mk. Assembly files are not checked.

    NEO3X_LIZARD=~/src/devtools/lizard python3 -I tools/check_duplicates.py

## code-graph: searching code by meaning

neo3x itself is indexed too (`.code-graph/`, not in git): before writing a
function, `semantic_code_search` finds existing code that does the job and
`similar` lists the functions closest to one. After larger changes:
`code-graph-mcp incremental-index` in `~/src/neo3x`.

### Neo98

`~/src/neo98` is a full clone of Neo98 for reference (not built). It has a
code-graph index (`.code-graph/`, excluded from git there); the code-graph
MCP answers `project_map`, `semantic_code_search`, `get_call_graph` and
`module_overview` for it, and the CLI works without the server:

    cd ~/src/neo98 && code-graph-mcp search 'modify_ldt descriptor'
    cd ~/src/neo98 && code-graph-mcp callgraph Win16DosCall

After `git pull` there: `code-graph-mcp incremental-index`.
