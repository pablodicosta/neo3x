; SPDX-License-Identifier: GPL-2.0-or-later
; A library without data that uses LIBONE.
%define MODULE 'LIBTWO'
%define LIBRARY
%define DATA_SEGMENT 0
%define HEAP_SIZE 0
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE LIBONE, 'LIBONE'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"
start:
    push ax
    log "LIBTWO starts, AX", ax
    log " CX", cx
    mov ax, ds
    sub ax, di
    log " DS less DI", ax
    MOV_SEGMENT ax, 1
    mov bx, cs
    sub ax, bx
    log " its code segment", ax
    pop ax
    retf
    EXPORT 1, 'WEP', wep
wep:
    push bp
    mov bp, sp
    log "LIBTWO ends", word [bp + 6]
    pop bp
    mov ax, 1
    retf                        ; leaves the argument, as in some libraries in C
    EXPORT 2, 'COUNTTWICE', count_twice
count_twice:
    CALL_IMPORT_NAME LIBONE, 'COUNT'
    CALL_IMPORT LIBONE, 2
    retf
    EXPORT 3, 'FIXED', fixed
fixed:                          ; a fixed block: only a library gets one
    kernel GlobalAlloc, 0, dword 100
    push ax
    kernel GlobalFlags, ax
    mov dx, ax
    pop ax
    retf
MODULE_END
