; SPDX-License-Identifier: GPL-2.0-or-later
; A library with data, a WEP, and segments that are loaded when they are called.
%define MODULE 'LIBONE'
%define LIBRARY
%define HEAP_SIZE 0x300
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"

start:                          ; what a library finds at its start
    pusha
    log "LIBONE starts, AX", ax
    log " CX", cx
    log " SI", si
    log " ES", es
    mov ax, ds
    sub ax, di
    log " DS less DI", ax
    mov ax, ds
    sub ax, dx
    log " DS less DX", ax
    logm " start of its data", ds, 0, 16
    MOV_SEGMENT ax, 2
    mov bx, ds
    sub ax, bx
    log " its data segment", ax
    popa
    kernel LocalInit, 0, 0, cx
    log " LocalInit", ax
    inc word [starts]
    mov ax, 1
    retf

    EXPORT 1, 'WEP', wep
wep:                            ; pascal (reason)
    push bp
    mov bp, sp
    log "LIBONE ends", word [bp + 6]
    push ds
    pop es
    MOV_SEGMENT ax, 1
    kernel GetModuleUsage, ax
    log " in use", ax
    pop bp
    mov ax, 1
    retf 2

    EXPORT 2, 'COUNT', count
count:                          ; counts in the library's own data
    mov ax, ds
    nop
    push ds
    mov ds, ax
    inc word [counter]
    mov ax, [counter]
    pop ds
    retf

    EXPORT 3, 'PROLOGUE', prologue
prologue:                       ; the other prologue; gives its DS
    push ds
    pop ax
    nop
    push ds
    mov ds, ax
    mov ax, ds
    pop ds
    retf

    EXPORT 5, 'LATE', late
late:                           ; calls the segment that is loaded late
    CALL_SEGMENT 3, in_segment_3
    retf

    EXPORT 6, 'BYENTRY', by_entry
by_entry:
    CALL_ENTRY 8
    retf

    EXPORT 7, 'STARTS', count_of_starts
count_of_starts:
    mov ax, ds
    nop
    push ds
    mov ds, ax
    mov ax, [starts]
    pop ds
    retf

SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
counter: dw 100
starts: dw 0

SEGMENT_BEGIN 3, CODE | MOVEABLE | DISCARDABLE
in_segment_3:
    mov ax, 0x3333
    retf
    EXPORT 8, 'INTHREE', exported_in_3
exported_in_3:
    mov ax, 0x9999
    retf
MODULE_END
