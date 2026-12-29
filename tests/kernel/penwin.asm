; SPDX-License-Identifier: GPL-2.0-or-later
; A library that lists, in `__GP`, places where it may fault. KERNEL looks for
; such a table only in modules with certain names; PENWIN is one of them.
%define MODULE 'PENWIN'
%define LIBRARY
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"

start:
    mov ax, 1
    retf

    EXPORT 1, 'WEP', wep
wep:
    mov ax, 1
    retf 2

    EXPORT 2, 'READWORD', read_word
read_word:                      ; WORD pascal (far pointer); 7777h if it is bad
    push bp
    mov bp, sp
    mov bx, 0x2222
    mov cx, 0x3333
    mov dx, 0x4444
    mov si, 0x5555
    mov di, 0x6666
.guarded:
    les di, [bp + 6]
    mov ax, [es:di]
.after:
    mov sp, bp
    pop bp
    retf 4
.bad:                           ; on the stack: IP and the error code
    log "goes on, BX", bx
    log " CX", cx
    log " DX", dx
    log " SI", si
    log " DI", di
    mov ax, bp
    sub ax, sp
    log " BP less SP", ax
    pop ax
    sub ax, .guarded
    log " IP less the guarded place", ax
    pop ax                      ; 0, or the bad selector without its two low bits
    test ax, ax
    jz .none
    mov bx, [bp + 8]
    and bx, 0xfffc
    sub ax, bx
    log " error code less the selector", ax
    jmp .logged
.none:
    note " no error code"
.logged:
    mov ax, 0x7777
    jmp .after

    EXPORT 3, 'GUARDED', read_word.guarded
    EXPORT 4, 'AFTER', read_word.after

SEGMENT_BEGIN 2, DATA | PRELOAD
    times 16 db 0
    EXPORT 5, '__GP', table
table:
.row:
    dw 0xffff, read_word.guarded, read_word.after, read_word.bad
    RELOCATION 2, 0, .row - segment_begin2, 1, 0
    dw 0
MODULE_END
