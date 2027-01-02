; SPDX-License-Identifier: GPL-2.0-or-later
; A program that imports a library whose file ends in .EXE
%ifndef MODULE
    %define MODULE 'USEEXE'
%endif
%ifndef LIBRARY_NAME
    %define LIBRARY_NAME 'LIBEXE'
%endif
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE LIBEXE, LIBRARY_NAME
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
start:
    kernel InitTask
    kernel WaitEvent, 0
    CALL_IMPORT LIBEXE, 2
    log %strcat(MODULE, ' runs, and its library says'), ax
    mov ax, 0x4c00
    int 0x21
MODULE_END
