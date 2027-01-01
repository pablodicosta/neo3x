; SPDX-License-Identifier: GPL-2.0-or-later
; The libraries LIBBASE, LIBMID (uses LIBBASE) and LIBTOP (uses both). At its end each tells
; which of them are still there, and calls those it uses from a segment that was not
; loaded until then.
%define LIBRARY
%include "ne.inc"
%include "kernel.inc"
%ifdef USES_BASE
MODULE_REFERENCE LIBBASE, 'LIBBASE'
%endif
%ifdef USES_MIDDLE
MODULE_REFERENCE LIBMID, 'LIBMID'
%endif
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"

%macro IS_THERE 2               ; title, where its name is
    kernel GetModuleHandle, ds, word %2
    test ax, ax
    jz %%gone
    kernel GetModuleUsage, ax
    log %1, ax
    jmp %%done
%%gone:
    note %strcat(%1, ' is gone')
%%done:
%endmacro

start:
    note %strcat(MODULE, ' starts')
    mov ax, 1
    retf

    EXPORT 1, 'WEP', wep
wep:                            ; pascal (reason)
    push bp
    mov bp, sp
    push ds
    push si
    push di
    MOV_SEGMENT ax, 2
    mov ds, ax
    note %strcat(MODULE, ' ends')
    IS_THERE '  LIBBASE in use', base
    IS_THERE '  LIBMID in use', middle
    IS_THERE '  LIBTOP in use', top
%ifdef USES_BASE
    CALL_SEGMENT 3, work
    log '  it still works', ax
%endif
    pop di
    pop si
    pop ds
    pop bp
    mov ax, 1
    retf 2

    EXPORT 2, 'VALUE', value
value:
    mov ax, 0x0101
    retf
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
base: db 'LIBBASE', 0
middle: db 'LIBMID', 0
top: db 'LIBTOP', 0
%ifdef USES_BASE
SEGMENT_BEGIN 3, CODE | MOVEABLE | DISCARDABLE
work:
    push si
    CALL_IMPORT LIBBASE, 2
    mov si, ax
  %ifdef USES_MIDDLE
    CALL_IMPORT LIBMID, 2
    add si, ax
  %endif
    mov ax, si
    pop si
    retf
%endif
MODULE_END
