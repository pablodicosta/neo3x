; SPDX-License-Identifier: GPL-2.0-or-later
; ExitKernel, which USER's ExitWindows calls: Windows ends while programs run.
%define MODULE 'ENDING'
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE LIBTWO, 'LIBTWO'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

start:
    kernel InitTask
    kernel WaitEvent, 0
    CALL_IMPORT LIBTWO, 2
    log "COUNTTWICE", ax
    MOV_SEGMENT ax, 1
    kernel SetTaskSignalProc, 0, ax, word signalled
    TEXT 'TASKB w'
    kernel WinExec, ds, last_text, 1
    kernel Yield
    kernel GetNumTasks
    log "GetNumTasks", ax
    kernel ExitKernel, 0
    note "it came back"
    mov ax, 0x4c00
    int 0x21

signalled:
    note "a signal"
    xor ax, ax
    retf 10
MODULE_END
