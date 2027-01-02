; SPDX-License-Identifier: GPL-2.0-or-later
; KERNEL's memory in 386 Enhanced mode: how large a block can be, and what GlobalCompact throws
; out. In Standard mode the original has no memory for the first, and keeps the code that was
; used last when it is asked for the second.
%define MODULE 'MEM386'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_BEGIN 3, CODE | MOVEABLE | DISCARDABLE
    times 300 db 0x90
in_3:
    mov ax, 0x3333
    retf
SEGMENT_BEGIN 4, CODE | MOVEABLE | DISCARDABLE
    times 3000 db 0x90
in_4:
    mov ax, 0x4444
    retf
SEGMENT_BEGIN 5, CODE | MOVEABLE | DISCARDABLE | PRELOAD
    times 300 db 0x90
compact_here:                   ; and it goes itself
    kernel GlobalCompact, dword -1
    mov ax, 0x5555
    retf
SEGMENT_AGAIN 1
%include "log.inc"

%macro BLOCK 2                  ; title, size
    kernel GlobalAlloc, 2, dword %2
    mov si, ax
    test ax, ax
    setnz al
    mov ah, 0
    log %1, ax
    kernel GlobalSize, si
    logd '    size', dx, ax
    kernel GlobalFree, si
%endmacro
%macro THERE 2                  ; title, selector: is it in memory
    lar ax, %2
    shr ax, 15
    log %1, ax
%endmacro
%macro COMPACT 2                ; title, size
    note %1
    CALL_SEGMENT 3, in_3
    CALL_SEGMENT 4, in_4
    kernel GlobalAlloc, 0x102, dword 5000
    mov [data], ax
    kernel GlobalAlloc, 0x2102, dword 5000
    mov [shared], ax
    kernel GlobalCompact, dword %2
    MOV_SEGMENT si, 3
    THERE '  code', si
    MOV_SEGMENT si, 4
    THERE '  more code', si
    THERE '  data', [data]
    THERE '  shared data', [shared]
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    BLOCK '8 MB', 0x800000
    BLOCK '16 MB less 64 KB', 0xff0000
    BLOCK '16 MB less 64 KB and 1', 0xff0001
    BLOCK '16 MB', 0x1000000
    kernel GlobalAlloc, 2, dword 100
    mov si, ax
    kernel GlobalReAlloc, si, dword 0xff0001, 2
    log 'GlobalReAlloc to more than that', ax
    kernel GlobalFree, si
    kernel GlobalCompact, dword 0
    logd 'GlobalCompact(0)', dx, ax
    kernel GlobalCompact, dword -1
    logd 'GlobalCompact(-1)', dx, ax

    COMPACT 'GlobalCompact(0)', 0
    COMPACT '-1', -1
    COMPACT '-65536', -65536
    COMPACT '64 MB', 0x4000000
    CALL_SEGMENT 5, compact_here
    log 'from a segment that goes', ax
    CALL_SEGMENT 3, in_3
    log 'and it is called again', ax
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
data: dw 0
shared: dw 0
MODULE_END
