; SPDX-License-Identifier: GPL-2.0-or-later
; Faults: one that a library expects, and one that ends a program.
%define MODULE 'FAULTS'
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE PENWIN, 'PENWIN'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

BAD_SELECTOR equ 0xfff7
NO_FAULT_BOX equ 2              ; SetErrorMode: a program that faults ends without a message
%macro READ_WORD 3              ; name, segment, offset
    push %2
    push word %3
    CALL_IMPORT PENWIN, 2
    log %1, ax
%endmacro
%macro ASK 3                    ; name, ordinal in PENWIN, distance
    kernel GetProcAddress, [penwin], word 0, word %2
    add ax, %3
    kernel HasGPHandler, dx, ax
    test ax, ax
    setnz al
    mov ah, 0
    log %1, ax
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    TEXT 'PENWIN'
    kernel GetModuleHandle, ds, last_text
    mov [penwin], ax

    READ_WORD "a good pointer", ds, value
    READ_WORD "a bad selector", word BAD_SELECTOR, 0x0012
    READ_WORD "the selector 0", word 0, 0x0012
    READ_WORD "beyond the end", ds, 0xfff0
    kernel GlobalAlloc, 0x0102, dword 100
    mov [memory], ax
    kernel GlobalReAlloc, [memory], dword 0, 2
    READ_WORD "a block that was thrown out", word [memory], 0
    ASK "HasGPHandler before", 3, -1
    ASK "at the start", 3, 0
    ASK "at the end", 4, 0
    ASK "of another function", 1, 0

    ; A program that faults, and what is left of it
    kernel SetErrorMode, NO_FAULT_BOX
    log "SetErrorMode gives the old one", ax
    kernel SetErrorMode, NO_FAULT_BOX
    log "and now", ax
    kernel GetNumTasks
    mov [count], ax
    TEXT 'TASKB f'
    kernel WinExec, ds, last_text, 1
    cmp ax, 32
    seta al
    mov ah, 0
    log "started", ax
.wait:
    kernel Yield
    kernel GetNumTasks
    cmp ax, [count]
    jne .wait
    note "it is gone"
    TEXT 'TASKB'
    kernel GetModuleHandle, ds, last_text
    log "its module", ax
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
penwin: dw 0
memory: dw 0
count: dw 0
value: dw 0x1234
MODULE_END
