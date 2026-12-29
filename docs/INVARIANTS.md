<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Guarantees

What neo3x must always do. Each line names the test that guards it; `make
check` runs them all before every commit. A milestone adds its lines when it
is finished. Only the user changes or removes a line, or weakens its test.

## M0: repository and dev tooling

| Guarantee | Test |
|---|---|
| `make` builds `neo3x` on Linux x86-64; `neo3x --version` prints `neo3x <version>` | ctest `neo3x_version` |
| `make test` runs every `test_*.py` under tests/; `make check` also runs every `vmtest_*.py`, and fails if any test is skipped | `make check` itself |
| QEMU's interrupt log becomes a list of INT calls with their registers: only the vectors asked for, software interrupts unless told otherwise | `tests/setup/test_qemu.py` IntLog |
| Characters and key combinations become QEMU key names; characters with no key are refused | `tests/setup/test_qemu.py` Keys |
| Text-mode screens decode as code page 437 | `tests/setup/test_qemu.py` TextMode |
| The refvm MCP server answers `initialize` (with the client's protocol version), `tools/list` (every tool with a schema), `tools/call`, and gives an error for an unknown tool; notifications get no reply | `tests/tools/test_refvm_mcp.py` |
| The reference VM boots a DOS floppy; reads a text-mode screen exactly, without OCR; presses keys, types and waits for text; saves, lists and restores snapshots; starts and stops interrupt tracing; reports status; quits | `tests/vmtest_refvm.py` |
| The MCP server drives the same running VM (status, screen text) | `tests/vmtest_refvm.py` |
| Neither the disk nor the floppy given to the reference VM is ever written | `tests/vmtest_refvm.py` |
| No block of 70 tokens or more appears twice in src/, setup/, tools/ or tests/, even with other names or constants; the detector finds such copies across files | `tests/tools/test_check_duplicates.py` |

## M1: installer

| Guarantee | Test |
|---|---|
| From the Windows 3.1 floppy images (a folder of them), the installer runs Setup unattended and makes a machine: `drive_c/WINDOWS` with every file of `REQUIRED` and the four program groups, `reference/disk.img` and `reference/boot.img`, `machine.json`, `setup.log` | `tests/vmtest_setup.py` |
| The user's media are never written | `tests/vmtest_setup.py`, `tests/setup/test_media.py` |
| The reference VM of a machine starts Windows 3.1 to Program Manager (`refvm launch --machine`), and its interrupt trace shows INT 21h and INT 31h calls; its disk is never written | `tests/vmtest_setup.py` |
| An installed WINDOWS folder is imported unchanged, and starts | `tests/vmtest_setup.py` |
| Media are found as image files, a folder of images, one folder per disk or one merged folder, whatever the case of the names; files that differ between disks, a missing disk (named) and versions other than 3.1 are refused | `tests/setup/test_media.py` |
| The disk has one FAT16 partition at sector 63 with a correct CHS partition entry; files go in and out unchanged; floppies keep their boot code | `tests/setup/test_fat.py` |
| Downloads are used only with the pinned SHA-256, and only once; FreeDOS comes from the pinned URLs unless another source is given (a base URL or a local folder), which must have the same files | `tests/setup/test_toolkit.py` |
| The two Setup questions are answered from their OCR text; error screens are recognized; SETUP.SHH selects VGA, PS/2 mouse, no network, no tutorial, exit to DOS | `tests/setup/test_neo3x_setup.py` |
| A machine folder in use is never overwritten | `tests/setup/test_neo3x_setup.py` |
