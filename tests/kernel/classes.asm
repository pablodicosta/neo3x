; SPDX-License-Identifier: GPL-2.0-or-later
; What TOOLHELP says of USER and GDI. The list of window classes, against the
; structures in USER's own segment, beginning where USER's UserSeeUserDo(5)
; says; the kinds of objects in GDI's heap; and how much is free.
%define MODULE 'CLASSES'
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
%include "toolhelp.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro LESS 3                   ; title, word of the entry, offset in USER's structure
    mov ax, [entry + %2]
    sub ax, [es:bx + %3]
    log %1, ax
%endmacro

start:
    mov [instance], di
    mov [previous], si
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, [instance]
    cmp word [previous], 0      ; the second one, started below: it only ends
    jne .second

    mov word [heaps], SYSHEAPINFO_SIZE
    toolhelp SystemHeapInfo, ds, heaps
    log "SystemHeapInfo", ax
    toolhelp GlobalHandleToSel, [heaps + 8]
    mov [user_data], ax
    mov [before], sp
    push word 5                 ; the first class
    push word 0
    push word 0
    push word 0
    mov [pushed], sp
    CALL_IMPORT USER, 216       ; UserSeeUserDo
    mov [ours], ax
    mov ax, sp
    mov sp, [before]
    sub ax, [pushed]
    log "UserSeeUserDo removes", ax

    mov word [entry], CLASSENTRY_SIZE
    toolhelp ClassFirst, ds, entry
.each:
    test ax, ax
    jz .done
    logs "class", ds, entry + 6
    mov word [module], MODULEENTRY_SIZE
    toolhelp ModuleFindHandle, ds, module, [entry + 4]
    logs " of", ds, module + 4
    mov es, [user_data]
    mov bx, [ours]
    log " signature", word [es:bx + 2]
    LESS " owner less the structure's", 4, 0x14
    LESS " next less the structure's", 0x106, 0
    push ds
    push word [es:bx + 4]       ; the name: an atom of USER's
    push ds
    push word name
    push word 80
    mov ds, [user_data]
    CALL_IMPORT KERNEL, KERNEL_GetAtomName
    pop ds
    logs " the atom's name", ds, name
    mov es, [user_data]
    mov bx, [ours]
    mov ax, [es:bx]
    mov [ours], ax
    toolhelp ClassNext, ds, entry
    jmp .each
.done:
    log "ClassNext at the end", ax
    log "left of USER's list", word [ours]
    log "next in the last entry", word [entry + 0x106]

    mov word [entry], CLASSENTRY_SIZE - 1
    toolhelp ClassFirst, ds, entry
    log "ClassFirst with another size", ax
    toolhelp ClassFirst, 0, 0
    log "ClassFirst without a place", ax
    note "GDI's heap"
%macro OBJECT 1-*               ; what makes it: its entry in the heap
    gdi %{1:-1}
    mov [object], ax
    call find_object
    log %str(%1), word [local + 0x0e]
%endmacro
    OBJECT CreatePen, 0, 1, dword 0
    log " type of the heap", word [local + 0x12]
    log " flags", word [local + 0x0a]
    OBJECT CreateSolidBrush, dword 0xff
    OBJECT CreateHatchBrush, 1, dword 0xff
    OBJECT CreateFont, 10, 0, 0, 0, 400, 0, 0, 0, 0, 0, 0, 0, 0, dword 0
    OBJECT CreateBitmap, 8, 8, 1, 1, dword 0
    OBJECT CreateRectRgn, 0, 0, 10, 10
    TEXT "DISPLAY"
    gdi CreateDC, ds, last_text, dword 0, dword 0, dword 0
    mov [object], ax
    call find_object
    log "a device context", word [local + 0x0e]
    gdi CreateMetaFile, dword 0
    mov [object], ax
    call find_object
    log "a metafile's device context", word [local + 0x0e]
    push ds
    push word palette
    CALL_IMPORT GDI, 360        ; CreatePalette
    mov [object], ax
    call find_object
    log "a palette", word [local + 0x0e]
    gdi GetStockObject, 7
    mov [object], ax
    call find_object
    log "the black pen", word [local + 0x0e]

    note "USER's heap"
    SIZE local, LOCALENTRY_SIZE
    toolhelp LocalFirst, ds, local, [user_data]
    log "LocalFirst", ax
    log " type of the heap", word [local + 0x12]
    log " type", word [local + 0x0e]

    ; When a library or a program goes, USER gives the windows whose procedure is in it, or in
    ; nobody's memory, its own procedure. Memory that a program made its code in is the program's.
    note "a procedure in memory of the program"
    kernel GlobalAlloc, 0, dword 0x100
    mov [procedure + 2], ax
    mov es, ax
    mov byte [es:0], 0xea       ; JMP FAR DefWindowProc
    TEXT 'USER'
    kernel GetModuleHandle, ds, last_text
    kernel GetProcAddress, ax, dword 107
    mov es, [procedure + 2]
    mov [es:1], ax
    mov [es:3], dx
    kernel PrestoChangoSelector, [procedure + 2], [procedure + 2]
    TEXT 'static'
    user CreateWindow, ds, last_text, ds, last_text, dword 0, 0, 0, 10, 10, 0, 0, [instance], dword 0
    mov [window], ax
    user SetWindowLong, [window], -4, dword [procedure]
    TEXT 'LZEXPAND.DLL'
    kernel LoadLibrary, ds, last_text
    cmp ax, 32
    seta dl
    mov dh, 0
    log "loaded", dx
    kernel FreeLibrary, ax
    call same_procedure
    TEXT 'CLASSES.EXE'
    kernel WinExec, ds, last_text, 1
    cmp ax, 32
    seta dl
    mov dh, 0
    log "started", dx
.wait:
    user PeekMessage, ds, word entry, 0, 0, 0, 1
    kernel GetNumTasks
    cmp ax, 1
    ja .wait
    call same_procedure
    note "end"
.second:
    mov ax, 0x4c00
    int 0x21

same_procedure:
    user GetWindowLong, [window], -4
    sub ax, [procedure]
    sbb dx, [procedure + 2]
    logd "the window's procedure less the program's", dx, ax
    ret

; The entry of GDI's heap whose handle is in [object]; no type if there is none
find_object:
    SIZE local, LOCALENTRY_SIZE
    toolhelp LocalFirst, ds, local, [heaps + 0x0a]
.next:
    test ax, ax
    jz .none
    mov ax, [local + 4]
    cmp ax, [object]
    je .found
    toolhelp LocalNext, ds, local
    jmp .next
.none:
    mov word [local + 0x0e], 0xffff
    ret
.found:                         ; and the mark in the object itself
    mov ax, [heaps + 0x0a]
    or ax, 1
    mov es, ax
    mov bx, [local + 6]
    log "mark of the next", word [es:bx + 2]
    ret

SEGMENT_AGAIN 2
instance: dw 0
previous: dw 0
user_data: dw 0
ours: dw 0
before: dw 0
pushed: dw 0
heaps: times SYSHEAPINFO_SIZE db 0
entry: times CLASSENTRY_SIZE db 0
module: times MODULEENTRY_SIZE db 0
name: times 80 db 0
object: dw 0
window: dw 0
procedure: dd 0
local: times LOCALENTRY_SIZE db 0
palette: dw 0x300, 1
    dd 0x000000ff
MODULE_END
