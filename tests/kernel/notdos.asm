; SPDX-License-Identifier: GPL-2.0-or-later
; Functions of INT 21h that DOS does not have. Programs ask in this way whether there are long
; names for files (71h, from Windows 95 on).
%define MODULE 'NOTDOS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%macro TRY 3
    mov ax, %1
    mov bx, 0x1111
    mov cx, 0x2222
    mov dx, name
    mov di, buffer
    push ds
    pop es
    %2
    int 0x21
    pushf
    log %3, ax
    popf
    sbb ax, ax
    neg ax
    log '    carry', ax
%endmacro
start:
    kernel InitTask
    kernel WaitEvent, 0
    TRY 0x71a0, stc, '71A0h, carry set'
    TRY 0x71a0, clc, '71A0h, carry clear'
    TRY 0x7139, stc, '7139h, carry set'
    TRY 0x7139, clc, '7139h, carry clear'
    TRY 0x7160, stc, '7160h, carry set'
    TRY 0x6d01, stc, '6D01h, carry set'
    TRY 0x6d01, clc, '6D01h, carry clear'
    TRY 0xff34, stc, 'FF34h, carry set'
    TRY 0x6b12, stc, '6B12h, carry set'
    TRY 0x6b12, clc, '6B12h, carry clear'
    mov ax, 0x4c00
    int 0x21
SEGMENT_AGAIN 2
name: db 'C:\SOME', 0
buffer: times 300 db 0
MODULE_END
