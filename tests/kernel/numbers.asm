; SPDX-License-Identifier: GPL-2.0-or-later
; Errors of the coprocessor with WIN87EM.DLL, which has its function at interrupt 75h: one
; that the program has turned off, and more numbers than the coprocessor has room for.
%define MODULE 'NUMBERS'
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE WIN87EM, 'WIN87EM'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%macro FPMATH 1                 ; the number of what it is to do
    mov bx, %1
    CALL_IMPORT WIN87EM, 1
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    FPMATH 0                    ; begins
    FPMATH 11                   ; is there a coprocessor?
    log 'coprocessor', ax
    mov ax, 0x133f              ; nothing is told
    FPMATH 4
    fstcw [word_there]
    log 'the hardware has', word [word_there]
    FPMATH 5
    log 'and the program', ax

    note 'a number that is too large, and no error is wanted'
    fld qword [large]
    fistp word [place]
    fwait
    note '    it went on'
    fld qword [seven]
    fistp word [place]
    fwait
    log '    7', word [place]
    push bp
    mov bp, sp
    sub sp, 10
    fld qword [large]           ; with a place on the stack
    fistp qword [bp - 10]
    fwait
    mov sp, bp
    pop bp
    call far_calculation        ; and in another function than the one that waits
    fwait
    note '    it went on'

    note 'eleven numbers'
    mov cx, 11
    fldz
.push:
    mov [place], cx
    fild word [place]
    fwait                       ; or [place] may be another number when the error is served
    loop .push
    mov cx, 11
.add:
    faddp st1, st0
    loop .add
    fistp word [place]
    fwait
    log '    their sum', word [place]

    FPMATH 2                    ; ends
    note 'end'
    mov ax, 0x4c00
    int 0x21

far_calculation:
    push bp
    mov bp, sp
    sub sp, 4
    fld qword [seven]
    fchs
    fsqrt
    mov sp, bp
    pop bp
    ret

SEGMENT_AGAIN 2
word_there: dw 0
place: dw 0
large: dq 1e30
seven: dq 7.0
MODULE_END
