; SPDX-License-Identifier: GPL-2.0-or-later
; When KERNEL shows a box, and what it says: with user.asm in place of USER.
%define MODULE 'BOXES'
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE USER, 'USER'
SET_BUTTON equ 336
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro LOAD 1
    note %strcat('LoadLibrary ', %1)
    TEXT %1
    kernel LoadLibrary, ds, last_text
    log "  gives", ax
%endmacro
%macro START_PROGRAM 1
    note %strcat('WinExec ', %1)
    TEXT %1
    kernel WinExec, ds, last_text, 1
    cmp ax, 32
    jae %%started
    log "  gives", ax
    jmp short %%done
%%started:
    kernel Yield
    kernel Yield
    kernel Yield
%%done:
%endmacro

%macro CHOOSE 1
    note %strcat('the button ', %str(%1))
    push word %1
    CALL_IMPORT USER, SET_BUTTON
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel SetErrorMode, 0
    log "error mode", ax
    LOAD 'NOTHERE.DLL'
    LOAD 'C:\NOTHERE\NOTHERE.DLL'
    LOAD 'LIBMISS.DLL'
    START_PROGRAM 'NOTHERE.EXE'
    START_PROGRAM 'MISSES.EXE'
    START_PROGRAM 'SEVERAL.EXE'
    START_PROGRAM 'FAULTY.EXE p'
    START_PROGRAM 'FAULTY.EXE l'
    START_PROGRAM 'FAULTY.EXE s'
    START_PROGRAM 'FAULTY.EXE a'
    START_PROGRAM 'FAULTY.EXE x'
    START_PROGRAM 'FAULTY.EXE i'
    START_PROGRAM 'FAULTY.EXE u'
    CHOOSE 3
    START_PROGRAM 'FAULTY.EXE p'
    START_PROGRAM 'FAULTY.EXE s'
    START_PROGRAM 'FAULTY.EXE i'
    START_PROGRAM 'FAULTY.EXE x'
    CHOOSE 1
    note "SetErrorMode 8000h"
    kernel SetErrorMode, word 0x8000
    LOAD 'NOTHERE.DLL'
    LOAD 'LIBMISS.DLL'
    START_PROGRAM 'MISSES.EXE'
    START_PROGRAM 'SEVERAL.EXE'
    START_PROGRAM 'FAULTY.EXE p'
    note "SetErrorMode 1"
    kernel SetErrorMode, 1
    LOAD 'NOTHERE.DLL'
    START_PROGRAM 'FAULTY.EXE p'
    note "SetErrorMode 2"
    kernel SetErrorMode, 2
    LOAD 'NOTHERE.DLL'
    START_PROGRAM 'FAULTY.EXE p'
    START_PROGRAM 'FAULTY.EXE a'
    START_PROGRAM 'FAULTY.EXE q'
    START_PROGRAM 'FAULTY.EXE u'
    note "end"
    mov ax, 0x4c00
    int 0x21
MODULE_END
