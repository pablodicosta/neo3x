; SPDX-License-Identifier: GPL-2.0-or-later
; Waits for an event that never comes. Only for neo3x: the original waits for ever.
%define MODULE 'WAITS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"
start:
    kernel InitTask
    kernel WaitEvent, 0
    note "it waits"
    kernel WaitEvent, 0
    note "it came back"
    mov ax, 0x4c00
    int 0x21
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
MODULE_END
