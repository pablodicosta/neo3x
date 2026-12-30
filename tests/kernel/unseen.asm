; SPDX-License-Identifier: GPL-2.0-or-later
; Starts programs that end with an error for which USER (user.asm here) shows no
; box. Only for neo3x: Windows tells nobody. With the argument x it is one of them.
%define MODULE 'UNSEEN'
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE USER, 'USER'
SET_BUTTON equ 336
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
start:
    mov ax, [es:0x81]           ; with or without a space before it
    mov [argument], ax
    kernel InitTask
    kernel WaitEvent, 0
    cmp byte [argument], 'x'
    je .ends
    cmp word [argument], ' x'
    je .ends
    push word 0
    CALL_IMPORT USER, SET_BUTTON
    TEXT 'FAULTY.EXE u'
    kernel WinExec, ds, last_text, 1
    note "started"
    TEXT 'FAULTY.EXE p'
    kernel WinExec, ds, last_text, 1
    TEXT 'UNSEEN.EXE x'
    kernel WinExec, ds, last_text, 1
    mov ax, 0x4c00
    int 0x21
.ends:
    kernel FatalAppExit, 0, ds, word three_lines
SEGMENT_AGAIN 2
argument: dw 0
three_lines: db 'one', 10, 'two', 10, 'three', 0
MODULE_END
