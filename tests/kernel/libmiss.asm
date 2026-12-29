; SPDX-License-Identifier: GPL-2.0-or-later
; A library that needs one that is not there.
%define MODULE 'LIBMISS'
%define LIBRARY
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE MISSING, 'MISSING'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
start:
    CALL_IMPORT MISSING, 1
    mov ax, 1
    retf
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
MODULE_END
