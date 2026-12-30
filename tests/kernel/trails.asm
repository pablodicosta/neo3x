; SPDX-License-Identifier: GPL-2.0-or-later
; Mouse trails, through GDI's Escape (39), and what is in WIN.INI then.
%define MODULE 'TRAILS'
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
ESCAPE_FUNCTION equ 38
QUERY equ 8
MOUSE_TRAILS equ 39

%macro ESCAPE 1
    mov word [size], %1
    CALL_WITH GDI, ESCAPE_FUNCTION, [dc], MOUSE_TRAILS, 2, ds, word size, dword 0
    log %strcat("trails ", %str(%1)), ax
    log "  size after", word [size]
    TEXT 'windows'
    push ds
    push last_text
    TEXT 'MouseTrails'
    push ds
    push last_text
    push word 0x7777
    CALL_IMPORT KERNEL, 57
    log "  in WIN.INI", ax
%endmacro
start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, [instance]
    user GetDC, 0
    mov [dc], ax
    mov word [size], MOUSE_TRAILS
    CALL_WITH GDI, ESCAPE_FUNCTION, [dc], QUERY, 2, ds, word size, dword 0
    log "supported", ax
    ESCAPE 0
    ESCAPE 1
    ESCAPE 3
    ESCAPE 7
    ESCAPE 8
    ESCAPE 100
    ESCAPE -1
    ESCAPE -2
    ESCAPE -1
    ESCAPE -3
    ESCAPE 5
    ESCAPE -2
    ESCAPE -3
    ESCAPE 0
    ESCAPE -3
    ESCAPE -1
    ESCAPE -4
    ESCAPE 0
    TEXT 'windows'
    push ds
    push last_text
    TEXT 'MouseTrails'
    push ds
    push last_text
    TEXT '4'
    push ds
    push last_text
    CALL_IMPORT KERNEL, 59
    ESCAPE -1
    ESCAPE 2
    ESCAPE -2
    ESCAPE -1
    mov ax, 0x4c00
    int 0x21
SEGMENT_AGAIN 2
instance: dw 0
dc: dw 0
size: dw 0
MODULE_END
