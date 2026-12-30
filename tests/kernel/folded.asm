; SPDX-License-Identifier: GPL-2.0-or-later
; Segments whose contents are stored in short form ("iterated"): records of how
; often, how many bytes, and the bytes. Relocations are for the unfolded ones.
; Only data: the original faults when code is stored so.
%define MODULE 'FOLDED'
%include "ne.inc"
%include "kernel.inc"
ITERATED equ 8
%macro RECORD 2+                ; how often, the bytes
    dw %1, %%end - %%begin
%%begin:
    db %2
%%end:
%endmacro
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD | ITERATED, 0x60
    RECORD 16, 0
    RECORD 1, 'the data segment', 0
    RECORD 2, 'twice ', 0
    RECORD 0x20, 0
SEGMENT_AGAIN 1
%include "log.inc"

start:
    kernel InitTask
    kernel WaitEvent, 0
    logs "its data", ds, 16
    logm " after it", ds, 33, 16
    MOV_SEGMENT ax, 3
    mov es, ax
    logm "a segment", es, 0, 14
    logs " its last text", es, 14
    mov ax, [es:19]
    mov bx, cs
    sub ax, bx
    log " the selector there less that of the code", ax
    kernel GlobalSize, es
    log " its size", ax
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_BEGIN 3, DATA | MOVEABLE | ITERATED, 0x20
    RECORD 3, 'abcd'
    RECORD 2, 'x'
    RECORD 1, 'last', 0, 0xff, 0xff
    RELOCATION 2, 0, 19, 1, 0
MODULE_END
