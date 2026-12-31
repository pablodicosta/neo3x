; SPDX-License-Identifier: GPL-2.0-or-later
; A program asks USER to start Windows again: at once, and after a program of DOS.
%define MODULE 'RESTARTS'
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "steps.inc"
start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, [instance]
    WHICH_START
    log 'start', ax
    cmp ax, 1
    ja .second
    user ExitWindows, dword 0x42, 0
    log 'it goes on for now', ax
    jmp .end
.second:
    cmp ax, 2
    ja .third
    user ExitWindowsExec, ds, word program, ds, word parameters
    log 'it goes on for now', ax
    jmp .end
.third:
    LAST_START
    note 'end'
.end:
    mov ax, 0x4c00
    int 0x21
SEGMENT_AGAIN 2
instance: dw 0
program: db 'C:\WINDOWS\NOTHING.COM', 0
parameters: db 'one two', 0
MODULE_END
