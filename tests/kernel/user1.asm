; SPDX-License-Identifier: GPL-2.0-or-later
; Uses LIBBASE, LIBSICK, LIBMID and LIBTOP, in this order; user2.asm the other way round,
; without LIBSICK.
%ifndef MODULE
%define MODULE 'USER1'
%endif
%include "ne.inc"
%include "kernel.inc"
%ifdef OTHER_WAY
MODULE_REFERENCE LIBTOP, 'LIBTOP'
MODULE_REFERENCE LIBMID, 'LIBMID'
MODULE_REFERENCE LIBBASE, 'LIBBASE'
%else
MODULE_REFERENCE LIBBASE, 'LIBBASE'
MODULE_REFERENCE LIBSICK, 'LIBSICK'
MODULE_REFERENCE LIBMID, 'LIBMID'
MODULE_REFERENCE LIBTOP, 'LIBTOP'
%endif
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"
start:
    kernel InitTask
    kernel WaitEvent, 0
    note %strcat(MODULE, ' runs')
    CALL_IMPORT LIBBASE, 2
    CALL_IMPORT LIBMID, 2
    CALL_IMPORT LIBTOP, 2
    note %strcat(MODULE, ' ends')
    mov ax, 0x4c00
    int 0x21
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
MODULE_END
