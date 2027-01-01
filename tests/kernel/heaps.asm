; SPDX-License-Identifier: GPL-2.0-or-later
; Local heaps that a library makes in blocks of global memory, as OLE does: from 22h to the
; size of the block, one byte further than it has; and again in the same block, over an old one.
%define MODULE 'HEAPS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%macro HEAP 3                   ; title, first byte, last byte
    note %1
    kernel LocalInit, [block], %2, %3
    log '    LocalInit', ax
    call use
%endmacro
start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel GlobalAlloc, 0x2042, dword 0x1000
    or ax, 1
    mov [block], ax
    HEAP 'to the size', 0x22, 0x1000
    HEAP 'again, over it', 0x22, 0x1000
    HEAP 'again, to the last byte', 0x22, 0xfff
    HEAP 'from another place', 0x30, 0xfff
    HEAP 'the size alone', 0, 0xfd0
    kernel GlobalFree, [block]
    kernel GlobalAlloc, 0x2002, dword 0x1000 ; with what was there before
    or ax, 1
    mov [block], ax
    HEAP 'in new memory', 0x22, 0x1000
    mov es, [block]             ; what is left of a heap, with a damaged beginning
    mov bx, [es:6]
    mov word [es:bx + 6], 0x7777
    mov word [es:bx + 8], 0x7777
    HEAP 'over a damaged one', 0x22, 0x1000
    mov ax, 0x4c00
    int 0x21
use:
    push ds
    mov ds, [block]
    kernel LocalAlloc, 0, 100
    mov si, ax
    log '    the first', ax
    kernel LocalAlloc, 0, 200
    log '    the second', ax
    kernel LocalAlloc, 2, 300
    log '    a handle', ax
    kernel LocalSize, si
    log '    size of the first', ax
    kernel LocalCompact, 0
    log '    the largest free', ax
    pop ds
    ret
SEGMENT_AGAIN 2
block: dw 0
MODULE_END
