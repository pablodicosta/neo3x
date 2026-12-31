<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# The installer

    python3 -I setup/neo3x_setup.py [--machine DIR] [--user NAME] MEDIA...

MEDIA is any of: the floppy images of Windows 3.1, a folder holding them, a
folder with the disks' contents (one folder per disk, or all merged), or an
installed WINDOWS folder. The default machine folder is
`~/.local/share/neo3x/machines/win31`. Needs QEMU, mtools, nasm and
tesseract, and the network once, to download FreeDOS.

FreeDOS comes from the FreeDOS repository by default. `--freedos-source`
(or `$NEO3X_FREEDOS_SOURCE`) takes a mirror's base URL instead, or a local
folder holding `kernel.zip` and `freecom.zip` (for an install without
network). Whatever the source, the files must match the SHA-256 pinned in
setup/toolkit.json: FreeDOS 1.4, kernel 2043 and FreeCOM 0.86a.

## What it does

1. **Gathers the media** (setup/media.py). Images are copied, then read with
   mtools; all files go into one folder. SETUP.INF says which disks exist
   (`[disks]`, each with a marker file such as `DISK3`) and the version
   (`[data] Version`, 3.1.040 on the retail disks): a missing disk is named,
   and versions other than 3.1 are refused for now. Of an installed folder,
   the version is in USER.EXE and GDI.EXE (3.10), and `SYSTEM\SETUP.INF`
   says if it is Windows for Workgroups.
2. **Makes the disk** (setup/fat.py): a raw 128 MB image, one FAT16
   partition at sector 63 (16 heads, 63 sectors, as QEMU sees it), the files
   in `C:\W31SETUP`, and `NEO3X.SHH` (setup/shh.py): VGA, PS/2 mouse, US
   keyboard, no network, everything installed, no tutorial, the CONFIG.SYS
   changes saved as `*.WIN`, exit to DOS.
3. **Runs Setup** on a FreeDOS boot floppy (setup/freedos.py): the FreeDOS
   1.4 kernel and FreeCOM, downloaded once and checked against the SHA-256
   in setup/toolkit.json, and a boot sector assembled from the kernel's own
   `boot/boot.asm`. AUTOEXEC.BAT runs `SETUP /H:C:\W31SETUP\NEO3X.SHH` and
   then writes `NEO3X_SETUP_COMPLETE` to COM1. Setup brings its own XMS
   manager (XMSMMGR.EXE) for its Windows part, so no HIMEM is needed here.
4. **Answers two questions** Setup asks even when unattended, read from the
   screen with OCR:
   - "Setup cannot find or cannot update your system files on drive A":
     Setup looks for MS-DOS system files on the boot floppy, which holds
     FreeDOS. Cancel, and Setup puts those files in `C:\WINDOWS`.
   - "The updated version of your CONFIG.SYS file has been saved as
     C:\WINDOWS\CONFIG.WIN": OK.
   Any other stop (a known error text, or no completion within the time
   limit) fails the install and shows the last screen.
   Then it adds MCICDA.DRV, the driver for audio CDs: Setup names it in SYSTEM.INI but leaves it on the disks.
5. **Extracts** `C:\WINDOWS` into `drive_c/WINDOWS` and checks that the
   files neo3x needs are there.
6. **Keeps the reference VM**: the disk, and a FreeDOS floppy whose
   CONFIG.SYS loads Windows' own HIMEM.SYS and whose AUTOEXEC.BAT runs
   `WIN /S`. This is what Setup proposed in CONFIG.WIN and AUTOEXEC.WIN,
   without SMARTDRV, whose write cache would lose data when a VM is stopped.
7. **Checks** that Windows starts: the reference VM boots (its disk
   unchanged) until OCR finds "Program Manager".

A whole install takes about 70 seconds under QEMU TCG. An installed folder
skips steps 3 and 4: it is copied to `C:\WINDOWS` on a new disk.

## The machine folder

    drive_c/WINDOWS      Windows 3.1 as Setup installed it: neo3x's C:
    reference/disk.img   the same installation: the reference VM's disk
    reference/boot.img   FreeDOS floppy that starts it with WIN /S
    machine.json         versions, media, toolkit checksums
    setup.log            what the installer did

Start the reference VM with `python3 -I tools/refvm.py launch --machine DIR`.

The installer makes no drivers and leaves SYSTEM.INI alone: neo3x's drivers are built in
(docs/DRIVERS.md).

## Seen in the reference VM

While Windows 3.1 starts in Standard mode (DOSX) to Program Manager, QEMU
logs 1,356 protected-mode INT 21h and INT 31h calls, all from CPL 3:

- DPMI: 842 descriptor calls (0000h-000Ch; e.g. 0009h with access rights
  F3h, a DPL 3 data segment), 358 page calls (07xxh), 53 memory calls
  (05xxh), 15 interrupt-vector calls (02xxh), a few 03xxh, 04xxh and 06xxh.
- DOS: about 80 calls: find first/next with a DTA (1Ah, 4Eh, 2Fh), vectors
  (25h, 35h), open and close (3Dh, 3Eh), version (30h), current drive and
  folder (19h, 47h), and single 33h, 62h and DCh calls.

No read (3Fh) shows up, although Windows loads its modules from disk: to
explain in M3 (another way to DOS, or a gap in QEMU's log).
