; SPDX-License-Identifier: GPL-2.0-or-later
; Asks for what is not there. Only for neo3x, whose messages about it are tested.
%define MODULE 'BROKEN'
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE LIBONE, 'LIBONE'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
start:
    mov di, si                  ; the previous instance
    kernel InitTask
    kernel WaitEvent, 0
    test di, di
    jnz .second
    mov ax, 0x0a00              ; a function DPMI has and neo3x does not
    int 0x31
    mov ax, 0xef00              ; one that DOS does not have
    int 0x21
    TEXT 'NOTHERE.EXE'
    kernel WinExec, ds, last_text, 1
    TEXT 'BROKEN.EXE'
    kernel WinExec, ds, last_text, 1
    CALL_IMPORT_NAME LIBONE, 'NOTHERE'
    CALL_IMPORT LIBONE, 77
.second:
    mov bp, sp
    push cs
    call far_function
far_function:
    inc bp                      ; as Windows programs mark the frame of a far function
    push bp
    mov bp, sp
    call near_function
near_function:
    push bp
    mov bp, sp
    in al, 0x60
MODULE_END
