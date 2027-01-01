; SPDX-License-Identifier: GPL-2.0-or-later
; What programs read from the hardware themselves: the memory that the PC's clock chip
; (CMOS, ports 70h and 71h) says there is, with every form of IN and OUT.
%define MODULE 'PORTS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"
%macro REGISTER 1               ; into AL
    mov al, %1
    out 0x70, al
    jmp short %%later
%%later:
    in al, 0x71
%endmacro
%macro KILOBYTES 1              ; into AX, from two registers
    REGISTER %1
    mov bl, al
    REGISTER %1 + 1
    mov ah, al
    mov al, bl
%endmacro
start:
    kernel InitTask
    kernel WaitEvent, 0
    KILOBYTES 0x15
    log 'below 1 MB', ax
    KILOBYTES 0x17
    mov si, ax
    KILOBYTES 0x30
    sub ax, si
    log 'both numbers for the rest, one less the other', ax
    cmp si, 1024
    setae al
    mov ah, 0
    log 'at least 1 MB more', ax
    mov dx, 0x70                ; the other forms of these instructions
    mov al, 0x17
    out dx, al
    inc dx
    mov ax, 0x5500
    in al, dx
    mov cx, si
    sub al, cl
    log 'the same with DX', ax
    REGISTER 0x0d
    and al, 0x80
    mov ah, 0
    log 'its battery is good', ax
    mov ax, 0x4c00
    int 0x21
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
MODULE_END
