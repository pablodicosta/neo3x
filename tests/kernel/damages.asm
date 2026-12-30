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
    mov bx, [8]                 ; the table: its first word says how long it is
    mov word [bx], 0x1000
    kernel AddAtom, ds, second
    log "AddAtom with a wrong table", ax
    mov bx, [8]
    mov word [bx], 1

    call at_random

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

; Thousands of times: some words of the heap with the atoms get other values, then
; come calls for atoms. They come to an end, and leave KERNEL's own words alone.
ROUNDS equ 4000
at_random:
    push ds
    pop es
    mov bx, [6]
    mov ax, [bx + 6]            ; the first block
    mov [heap], ax
    mov cx, [bx + 10]           ; and the last
    add cx, 10
    sub cx, ax
    mov [heap_size], cx
    mov si, ax
    mov di, copy
    call .move
    mov si, 2                   ; all of KERNEL's words but those for the stack
    mov di, words
    mov cx, 8
    call .move
.round:
    mov si, copy
    mov di, [heap]
    mov cx, [heap_size]
    call .move
    call random
    and ax, 3
    mov cx, ax
    inc cx
.damage:
    call random
    xor dx, dx
    div word [heap_size]
    and dx, ~1
    mov bx, dx
    add bx, [heap]
    call random
    test ah, 0xc0
    jz .any
    and ax, 0x3ff               ; mostly an address in the segment
.any:
    mov [bx], ax
    loop .damage
    call random
    and al, 15
    add al, 'A'
    mov [letter], al
    kernel AddAtom, ds, letter
    kernel FindAtom, ds, second
    call random
    and ax, 0xff
    or ax, 0xc000
    push ax
    kernel GetAtomName, ax, ds, name, 40
    pop ax
    kernel DeleteAtom, ax
    mov si, 2
    mov di, words
    mov cx, 8
    cld
    repe cmpsb
    jne .changed
    dec word [rounds]
    jnz .round
    note "KERNEL's words are as they were"
    mov si, copy
    mov di, [heap]
    mov cx, [heap_size]
.move:
    cld
    rep movsb
    ret
.changed:
    log "a word of KERNEL's changed in round", word [rounds]
    ret
random:                         ; AX
    mov ax, 25173
    mul word [seed]
    add ax, 13849
    mov [seed], ax
    ret

SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
first: db 'First', 0
second: db 'Second', 0
third: db 'Third', 0
atom: dw 0
letter: db 0, 0
name: times 40 db 0
seed: dw 1
rounds: dw ROUNDS
heap: dw 0
heap_size: dw 0
words: times 8 db 0
copy: times 0x800 db 0
MODULE_END
