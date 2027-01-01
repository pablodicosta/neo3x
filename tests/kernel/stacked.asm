; SPDX-License-Identifier: GPL-2.0-or-later
; Where a program's stack begins when its file says so: in its data segment, or, for
; apart.asm, in a segment of its own.
%ifndef MODULE
%define MODULE 'STACKED'
%endif
%ifdef ELSEWHERE
  %define STACK_SEGMENT 3
%endif
%define STACK_POINTER 0x7f1     ; an odd one stays odd
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"
start:
    mov [first_sp], sp
    mov [first_bx], bx
    mov [first_cx], cx
    mov ax, ss
    mov dx, ds
    cmp ax, dx
    sete [is_same]
    kernel InitTask
    log 'CX of InitTask', cx
    kernel WaitEvent, 0
    log 'SP', word [first_sp]
    log 'BX', word [first_bx]
    log 'CX', word [first_cx]
    log 'SS is DS', word [is_same]
    log 'SP now', sp
    kernel GlobalSize, ds
    log 'size of DS', ax
    kernel GlobalSize, ss
    log 'size of SS', ax
    mov ax, 0x4c00
    int 0x21
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
first_sp: dw 0
first_bx: dw 0
first_cx: dw 0
is_same: dw 0
SEGMENT_BEGIN 3, DATA | MOVEABLE | PRELOAD
    times 0x1000 db 0
MODULE_END
