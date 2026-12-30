; SPDX-License-Identifier: GPL-2.0-or-later
; Loads a program's own copy of TOOLHELP.DLL, and counts its functions. Only for
; neo3x, which gives it its own in place of any file with that name.
%define MODULE 'WHOLE'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel LoadLibrary, ds, word library
    mov [handle], ax
    cmp ax, 32
    setae al
    mov ah, 0
    log "loaded", ax
    mov si, 50                  ; and WEP, which is 1
    mov word [count], 0
.next:
    kernel GetProcAddress, [handle], 0, si
    test dx, dx
    jz .none
    inc word [count]
.none:
    inc si
    cmp si, 84
    jb .next
    log "functions", word [count]
    kernel GetProcAddress, [handle], ds, word name
    test dx, dx
    setnz al
    mov ah, 0
    log "one by its name", ax
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
library: db 'C:\OWN\TOOLHELP.DLL', 0
name: db 'TaskFirst', 0
handle: dw 0
count: dw 0
MODULE_END
