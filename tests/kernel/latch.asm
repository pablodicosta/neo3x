; SPDX-License-Identifier: GPL-2.0-or-later
; An error of the coprocessor is interrupt 75h: a program's own function for it tells the
; hardware that it has been served, and the program goes on. (One error only: the
; processor that QEMU emulates for the original never tells a second one.)
%define MODULE 'LATCH'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"
start:
    kernel InitTask
    kernel WaitEvent, 0
    mov ax, 0x3575
    int 0x21
    mov [before], bx
    mov [before + 2], es
    push ds
    push cs
    pop ds
    mov dx, served
    mov ax, 0x2575
    int 0x21
    pop ds
    fninit
    fldcw [unmasked]
    fld1
    fldz
    fdivp st1, st0              ; 1 / 0
    fwait
    log 'times', word [count]
    log 'error', word [error]
    fninit                      ; all are turned off
    fld qword [large]
    fistp word [place]
    fwait
    log 'times', word [count]
    fninit
    push ds
    lds dx, [before]
    mov ax, 0x2575
    int 0x21
    pop ds
    mov ax, 0x4c00
    int 0x21

served:
    push ax
    push ds
    MOV_SEGMENT ax, 2
    mov ds, ax
    xor al, al
    out 0xf0, al                ; the latch of the coprocessor
    mov al, 0x65
    out 0xa0, al                ; both interrupt controllers: it has been served
    mov al, 0x62
    out 0x20, al
    fnstsw [error]
    and word [error], 0x7f
    fnclex
    inc word [count]
    pop ds
    pop ax
    sti
    iret
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
before: dd 0
count: dw 0
error: dw 0
place: dw 0
large: dq 1e30
unmasked: dw 0x0360             ; all six errors are told
MODULE_END
