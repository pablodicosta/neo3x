; SPDX-License-Identifier: GPL-2.0-or-later
; INT 21h 1Bh and 1Ch: how a disk is divided, and which kind it is. Against 36h, which says the same.
%define MODULE 'DISKKIND'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%macro IS 2                     ; title, memory that AX should have
    sub ax, [%2]
    log %1, ax
%endmacro
%macro KIND 3                   ; title, AH, drive
    note %1
    mov ah, 0x36
    mov dl, %3
    int 0x21
    mov [sectors], ax
    mov [bytes], cx
    mov [clusters], dx
    mov ah, %2
    mov al, 0x77
    mov dl, %3
    mov bx, 0x1111
    mov cx, 0x2222
    push ds
    stc
    int 0x21
    push ds
    pop es
    pop ds
    pushf
    mov [answer], ax
    mov [answer + 2], cx
    mov [answer + 4], dx
    mov [answer + 6], bx
    popf
    sbb ax, ax
    log ' carry', ax
    mov ax, [answer]
    cmp al, 0xff
    sete cl
    mov ch, 0
    log ' AL is FFh', cx
    cmp al, 0xff
    je %%none
    mov ah, 0
    IS ' sectors in a cluster less those of 36h', sectors
    mov ax, [answer + 2]
    IS ' bytes in a sector less', bytes
    mov ax, [answer + 4]
    IS ' clusters less', clusters
    mov bx, [answer + 6]
    mov al, [es:bx]
    mov ah, 0
    log ' which kind', ax
%%none:
%endmacro
start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel SetErrorMode, 1
    KIND '1Bh, this drive', 0x1b, 0
    KIND '1Ch, 0', 0x1c, 0
    KIND '1Ch, drive C:', 0x1c, 3
    KIND '1Ch, drive Q:', 0x1c, 17
    mov ax, 0x4c00
    int 0x21
SEGMENT_AGAIN 2
sectors: dw 0
bytes: dw 0
clusters: dw 0
answer: times 4 dw 0
MODULE_END
