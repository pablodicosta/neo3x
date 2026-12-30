; SPDX-License-Identifier: GPL-2.0-or-later
; The list of window classes: what TOOLHELP says of each, against the structure
; in USER's own segment, beginning where USER's UserSeeUserDo(5) says.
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
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, [instance]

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
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
instance: dw 0
user_data: dw 0
ours: dw 0
before: dw 0
pushed: dw 0
heaps: times SYSHEAPINFO_SIZE db 0
entry: times CLASSENTRY_SIZE db 0
module: times MODULEENTRY_SIZE db 0
name: times 80 db 0
MODULE_END
