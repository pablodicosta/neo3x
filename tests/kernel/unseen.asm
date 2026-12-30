; SPDX-License-Identifier: GPL-2.0-or-later
; Starts a program that ends with an error for which USER (user.asm here) shows no
; box. Only for neo3x: Windows tells nobody.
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
    kernel InitTask
    kernel WaitEvent, 0
    push word 0
    CALL_IMPORT USER, SET_BUTTON
    TEXT 'FAULTY.EXE u'
    kernel WinExec, ds, last_text, 1
    note "started"
    mov ax, 0x4c00
    int 0x21
MODULE_END
