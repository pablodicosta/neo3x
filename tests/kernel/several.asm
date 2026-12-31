; SPDX-License-Identifier: GPL-2.0-or-later
; A program that needs several libraries that are not there: two of its own, and one
; that it needs itself and that LIBMISS, which is there, needs too.
%define MODULE 'SEVERAL'
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE FIRST, 'FIRST'
MODULE_REFERENCE LIBMISS, 'LIBMISS'
MODULE_REFERENCE MISSING, 'MISSING'
MODULE_REFERENCE LAST, 'LAST'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
start:
    CALL_IMPORT FIRST, 1
    CALL_IMPORT LIBMISS, 1
    CALL_IMPORT MISSING, 1
    CALL_IMPORT LAST, 1
    mov ax, 1
    retf
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
MODULE_END
