; SPDX-License-Identifier: GPL-2.0-or-later
; What Windows makes of the beginning of exported functions when it loads their
; segment, by the flags of the export (1 exported, 2 the module's own data):
; those of a program and of a library; and the same with PatchCodeHandle.
%define MODULE 'EXPORTED'
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE LIBEXP, 'LIBEXP'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "exported.inc"
    BEGINS_WITH_PUSH 1, 'PUSH1', push_1, 1
    BEGINS_WITH_PUSH 2, 'PUSH2', push_2, 2
    BEGINS_WITH_PUSH 3, 'PUSH3', push_3, 3
    BEGINS_WITH_MOV 4, 'MOV1', mov_1, 1
    BEGINS_WITH_MOV 5, 'MOV3', mov_3, 3
not_exported:
    push ds
    pop ax
    nop
    retf

; ES:BX a function: its first byte, and if that is MOV AX, whether the number
; is that of the data segment in [data]
%macro SHOW 1                   ; title
    logm %1, es, bx, 1
    cmp byte [es:bx], 0xb8
    jne %%other
    mov ax, [es:bx + 1]
    sub ax, [data]
    log " its number less the data segment", ax
%%other:
%endmacro
%macro OURS 2                   ; title, label
    push cs
    pop es
    mov bx, %2
    SHOW %1
%endmacro
%macro THEIRS 1                 ; ordinal
    kernel GetProcAddress, [library], dword %1
    mov es, dx
    mov bx, ax
    SHOW "the library's next"
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    mov [data], ds
    OURS "PUSH DS, flags 1", push_1
    OURS "PUSH DS, flags 2", push_2
    OURS "PUSH DS, flags 3", push_3
    OURS "MOV AX, flags 1", mov_1
    OURS "MOV AX, flags 3", mov_3
    OURS "not exported", not_exported

    ; Written back as they were in the file
    kernel AllocCStoDSAlias, cs
    mov [alias], ax
    mov es, ax
    mov dword [es:push_1], 0xcb90581e
    mov dword [es:push_3], 0xcb90581e
    kernel PatchCodeHandle, cs
    mov [data + 2], ax
    mov ax, dx
    sub ax, [data + 2]
    log "PatchCodeHandle: DX less AX", ax
    OURS "PUSH DS, flags 1", push_1
    OURS "PUSH DS, flags 3", push_3
    OURS "not exported", not_exported
    kernel FreeSelector, [alias]

    kernel GetModuleHandle, ds, word library_name
    mov [library], ax
    kernel GetProcAddress, ax, dword 2
    mov es, dx
    mov bx, ax
    mov ax, [es:bx + 1]         ; the library's data segment, as every other one has to have it
    mov [data], ax
    THEIRS 1
    THEIRS 2
    THEIRS 3
    THEIRS 4
    THEIRS 5
    note "end"
    mov ax, 0x4c00
    int 0x21
    CALL_IMPORT LIBEXP, 1       ; never reached: loads the library with the program

SEGMENT_AGAIN 2
data: dw 0, 0
alias: dw 0
library: dw 0
library_name: db 'LIBEXP', 0
MODULE_END
