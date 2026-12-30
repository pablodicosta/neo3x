; SPDX-License-Identifier: GPL-2.0-or-later
; What a program changes in the selector of a block of its own, such as data
; that it makes code: is it still so when the block has moved or grown?
%define MODULE 'TURNED'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro BASE 0                   ; DX:AX: where the block is
    mov bx, [block]
    or bx, 1
    kernel GetSelectorBase, bx
%endmacro
%macro SHOW 1                   ; its rights and its limit
    mov bx, [block]
    or bx, 1
    xor ax, ax
    lar ax, bx
    log %1, ax
    xor ax, ax
    lsl ax, bx
    log "  limit", ax
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0

    note "code that was data"
    call make
    kernel PrestoChangoSelector, si, si
    SHOW "turned"
    call run
    call move
    SHOW "moved"
    call run
    kernel GlobalReAlloc, [block], dword 0x3000, 2
    sub ax, [block]
    log "GlobalReAlloc", ax
    SHOW "larger"
    call run
    kernel GlobalReAlloc, [block], dword 0x80, 2
    SHOW "smaller"
    call run
    kernel PrestoChangoSelector, si, si
    SHOW "turned back"
    kernel GlobalFree, [block]
    log "GlobalFree", ax

    note "data that can only be read"
    call make
    kernel SelectorAccessRights, si, 1, 0xf1
    SHOW "changed"
    call move
    SHOW "moved"
    kernel GlobalReAlloc, [block], dword 0x3000, 2
    SHOW "larger"
    kernel GlobalFree, [block]
    log "GlobalFree", ax

    note "end"
    mov ax, 0x4c00
    int 0x21

; [block], SI its selector: 100h bytes behind a larger block, with a function.
make:
    kernel GlobalAlloc, 2, dword 0x8000
    mov [before], ax
    or ax, 1
    kernel GetSelectorBase, ax
    mov [old], ax
    mov [old + 2], dx
.next:                          ; the first ones may go into gaps further down
    kernel GlobalAlloc, 2, dword 0x100
    mov [block], ax
    BASE
    cmp dx, [old + 2]
    ja .behind
    jb .next
    cmp ax, [old]
    jb .next
.behind:
    mov ax, [block]
    mov si, ax
    or si, 1
    mov es, si
    mov byte [es:0], 0xb8       ; mov ax, 1234h
    mov word [es:1], 0x1234
    mov byte [es:3], 0xcb       ; retf
    push ds
    pop es
    ret

; Frees the block before, and has all blocks moved together until this one is
; elsewhere.
move:
    BASE
    mov [old], ax
    mov [old + 2], dx
    kernel GlobalFree, [before]
    mov di, 20
.next:
    kernel GlobalCompact, dword -1
    BASE
    sub ax, [old]
    sbb dx, [old + 2]
    or ax, dx
    jnz .moved
    kernel GlobalAlloc, 2, dword 0x100
    dec di
    jnz .next
    note "it did not move"
.moved:
    ret

run:
    mov [function + 2], si
    xor ax, ax
    lar ax, si
    test ah, 8
    jz .data
    call far [function]
    log "  it runs", ax
    ret
.data:
    note "  it is data"
    ret

SEGMENT_AGAIN 2
before: dw 0
block: dw 0
old: dd 0
function: dw 0, 0
MODULE_END
