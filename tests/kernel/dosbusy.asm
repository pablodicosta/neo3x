; SPDX-License-Identifier: GPL-2.0-or-later
; INT 21h 34h: where DOS says whether it is at work, which a function that interrupts a program
; asks before it calls DOS. And a timer's function that does so.
%define MODULE 'DOSBUSY'
%include "ne.inc"
%include "kernel.inc"
%include "drivers.inc"
MODULE_REFERENCE SYSTEM, 'SYSTEM'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel GlobalFix, ds
    mov ah, 0x34
    stc
    int 0x21
    sbb ax, ax
    mov [place], bx
    mov [place + 2], es
    log 'carry', ax
    les bx, [place]
    mov al, [es:bx]
    mov ah, 0
    log 'at work', ax
    mov ah, 0x34
    int 0x21
    mov ax, es
    sub ax, [place + 2]
    sub bx, [place]
    or ax, bx
    log 'the place is always the same', ax
    system EnableSystemTimers   ; as USER does
    MOV_SEGMENT ax, 1
    system CreateSystemTimer, 50, ax, word at_times
    mov [timer], ax
.wait:
    cmp word [calls], 3
    jb .wait
    system KillSystemTimer, [timer]
    log 'the function got the version of DOS, and not 0', word [answered]
    mov ax, 0x4c00
    int 0x21
at_times:
    push ax
    push bx
    push cx
    push ds
    push es
    MOV_SEGMENT ax, 2
    mov ds, ax
    inc word [calls]
    les bx, [place]
    cmp byte [es:bx], 0
    jne .busy
    mov ah, 0x30
    int 0x21
    test al, al
    jz .busy
    mov word [answered], 1
.busy:
    pop es
    pop ds
    pop cx
    pop bx
    pop ax
    retf
SEGMENT_AGAIN 2
place: dd 0
timer: dw 0
calls: dw 0
answered: dw 0
MODULE_END
