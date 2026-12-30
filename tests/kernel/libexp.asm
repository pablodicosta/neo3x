; SPDX-License-Identifier: GPL-2.0-or-later
; A library for the program `exported`: functions that load their data segment
; from AX, exported with each combination of flags.
%define MODULE 'LIBEXP'
%define LIBRARY
%include "ne.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
start:
    mov ax, 1
    retf
%include "exported.inc"
    BEGINS_WITH_PUSH 1, 'PUSH1', push_1, 1
    BEGINS_WITH_PUSH 2, 'PUSH2', push_2, 2
    BEGINS_WITH_PUSH 3, 'PUSH3', push_3, 3
    BEGINS_WITH_MOV 4, 'MOV1', mov_1, 1
    BEGINS_WITH_MOV 5, 'MOV3', mov_3, 3
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
MODULE_END
