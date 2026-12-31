; SPDX-License-Identifier: GPL-2.0-or-later
; A program of DOS that does nothing, for restarts.asm.
bits 16
org 0x100
    mov ax, 0x4c00
    int 0x21
