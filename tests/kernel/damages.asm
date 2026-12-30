; SPDX-License-Identifier: GPL-2.0-or-later
; A program with mistakes: it writes over its atom table and its local heap. Only
; for neo3x, which goes on and says so; on the original it would hang.
%define MODULE 'DAMAGES'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"
start:
    kernel InitTask
    kernel WaitEvent, 0

    kernel InitAtomTable, 1     ; all atoms in one list
    kernel AddAtom, ds, first
    mov si, ax
    shl si, 2                   ; the entry's address
    kernel AddAtom, ds, second
    mov [atom], ax
    mov di, ax
    shl di, 2
    mov [di], si                ; the second's next is the first
    kernel FindAtom, ds, third
    log "FindAtom", ax
    kernel AddAtom, ds, third
    log "AddAtom", ax
    kernel FindAtom, ds, second
    sub ax, [atom]
    log "FindAtom of the second", ax
    kernel DeleteAtom, 0xffff
    log "DeleteAtom", ax

    kernel LocalAlloc, 0, 20
    mov di, ax
    kernel LocalAlloc, 0, 20
    mov si, ax
    kernel LocalAlloc, 0, 20
    kernel LocalFree, si
    mov cx, 40                  ; 40 bytes into the block of 20
    mov al, 0x11
    push ds
    pop es
    cld
    rep stosb
    kernel LocalAlloc, 0, 3000
    log "LocalAlloc", ax

    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
first: db 'First', 0
second: db 'Second', 0
third: db 'Third', 0
atom: dw 0
MODULE_END
