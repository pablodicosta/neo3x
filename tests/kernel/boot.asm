; SPDX-License-Identifier: GPL-2.0-or-later
; What KERNEL tells USER, with user.asm in its place: when Windows starts,
; loads libraries, starts programs, has nothing to do, and ends.
%define MODULE 'BOOT'
%include "ne.inc"
%include "kernel.inc"
%include "drivers.inc"
MODULE_REFERENCE SYSTEM, 'SYSTEM'
MODULE_REFERENCE USER, 'USER'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

IDLE_CALLS equ 334
SET_FREE equ 335

start:
    note "BOOT starts"
    kernel InitTask
    note "InitTask came back"
    kernel WaitEvent, 0
    note "WaitEvent came back"
    kernel GetCurrentTask
    mov [task], ax
    MOV_SEGMENT ax, 1
    mov [code], ax

    note "LoadLibrary"
    TEXT 'LIBONE.DLL'
    kernel LoadLibrary, ds, last_text
    mov [library], ax
    note "again"
    TEXT 'LIBONE.DLL'
    kernel LoadLibrary, ds, last_text
    kernel FreeLibrary, ax
    note "FreeLibrary"
    kernel FreeLibrary, [library]
    note "a library that refuses to start"
    TEXT 'LIBBAD.DLL'
    kernel LoadLibrary, ds, last_text

    note "Yield"
    kernel Yield
    note "Yield with a queue"
    kernel GlobalAlloc, 2, dword 64
    kernel SetTaskQueue, 0, ax
    kernel Yield
    note "OldYield"
    kernel OldYield
    note "DirectedYield"
    kernel DirectedYield, [task]

    note "a library that needs one that is not there"
    kernel SetErrorMode, word 0x8000 ; no box that asks for it
    TEXT 'LIBMISS.DLL'
    kernel LoadLibrary, ds, last_text
    note "a program that is not there"
    TEXT 'NOTHERE.EXE'
    kernel WinExec, ds, last_text, 1
    note "WinExec with 9 % of the resources"
    push word 9
    CALL_IMPORT USER, SET_FREE
    TEXT 'TASKB.EXE x'
    kernel WinExec, ds, last_text, 1
    log "WinExec", ax
    note "and with 10 %"
    push word 10
    CALL_IMPORT USER, SET_FREE
    TEXT 'TASKB.EXE x'
    kernel WinExec, ds, last_text, 1
    note "Yield"
    kernel Yield

    ; Nothing to do until a timer wakes the program. The timers are off until
    ; USER turns them on.
    CALL_IMPORT USER, IDLE_CALLS
    log "IsUserIdle while there was something to do", ax
    system EnableSystemTimers
    mov [ticks], word 3
    system CreateSystemTimer, 0, word [code], word tick
    mov [timer], ax
    kernel WaitEvent, 0
    system KillSystemTimer, [timer]
    CALL_IMPORT USER, IDLE_CALLS
    test ax, ax
    setnz al
    mov ah, 0
    log "IsUserIdle while waiting", ax

    note "end"
    mov ax, 0x4c05
    int 0x21

tick:
    push ds
    push ax
    MOV_SEGMENT ax, 2
    mov ds, ax
    dec word [ticks]
    jnz .not_yet
    kernel PostEvent, [task]
.not_yet:
    pop ax
    pop ds
    retf

SEGMENT_AGAIN 2
task: dw 0
code: dw 0
library: dw 0
timer: dw 0
ticks: dw 0
MODULE_END
