; SPDX-License-Identifier: GPL-2.0-or-later
; The function that MMSYSTEM tells about sound, for `waves` and others. It is called
; as an interrupt, so it has to be in a library, in a segment that never moves, and
; only takes notes: 8 words for each call.
%define MODULE 'LIBTOLD'
%define LIBRARY
%include "ne.inc"
FIXED equ 0
MOST equ 200
SEGMENT_BEGIN 1, CODE | FIXED | PRELOAD
start:
    mov ax, 1
    retf

    ; pascal (device, message, the program's double word, two double words): the last one first
    EXPORT 1, 'TOLD', told
told:
    push bp
    mov bp, sp
    push ds
    pusha
    MOV_SEGMENT ax, 2
    mov ds, ax
    mov bx, [calls]
    cmp bx, MOST
    jae .full
    inc word [calls]
    shl bx, 4
    xor si, si
.next:
    mov ax, [bp + 6 + si]
    mov [list + bx], ax
    add bx, 2
    add si, 2
    cmp si, 16
    jb .next
.full:
    popa
    pop ds
    pop bp
    retf 16

    ; Where the notes are: how many, and then they
    EXPORT 2, 'NOTES', notes
notes:
    MOV_SEGMENT dx, 2
    mov ax, calls
    retf
SEGMENT_BEGIN 2, DATA | FIXED | PRELOAD
    times 16 db 0
calls: dw 0
list: times MOST * 8 dw 0
MODULE_END
