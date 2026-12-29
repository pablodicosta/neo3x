; SPDX-License-Identifier: GPL-2.0-or-later
; Stands in for GDI while BOOT looks at what KERNEL does with USER.
%define MODULE 'GDI'
%define LIBRARY
%define DATA_SEGMENT 0
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"
start:
    note "GDI starts"
    mov ax, 1
    retf
    EXPORT 1, 'WEP', wep
wep:
    note "GDI ends"
    mov ax, 1
    retf 2
MODULE_END
