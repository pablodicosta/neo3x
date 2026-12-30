; SPDX-License-Identifier: GPL-2.0-or-later
; What a program finds in its command line, at 80h of its PSP, when the one that
; starts it says a wrong length: OLECLI has a blank there. TAIL starts itself.
%define MODULE 'TAIL'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro START 4                  ; what it is, the length, how many letters, what ends them
    note %1
    mov cx, %3
    mov ax, %4
    mov bl, %2
    call start_it
%endmacro

start:
    test si, si
    jnz started                 ; there is an instance before this one
    kernel InitTask
    kernel WaitEvent, 0
    START "the right length", 5, 5, 0
    START "a blank as the length, a longer text", ' ', 40, 0
    START "too long a length", 40, 5, 0
    START "no length", 0, 10, 0
    START "a shorter length", 5, 0x7f, 'x'
    START "a line's end", 5, 5, 13
    START "FFh as the length", 0xff, 0x7f, 'x'
    START "7Eh letters", 0x7e, 0x7e, 0
    START "a line's end after more than the length", 5, 10, 13
    START "a line's end before the length", 10, 5, 13
    START "no length, and a line's end", 0, 5, 13
    START "a line's end at once", 5, 0, 13
    START "nothing", 0, 0, 0
    START "nothing, but a length", 5, 0, 0
    START "a tab", 5, 0, 9
    START "a blank", 5, 0, ' '
    note "end"
    mov ax, 0x4c00
    int 0x21

; BL: the length to say, CX: how many letters, AL: what comes after them. The
; rest are letters again, with a line's end at BDh.
start_it:
    push ax
    push cx
    mov [line], bl
    mov si, line + 1
    mov al, 'a'
.next:
    mov [si], al
    inc si
    inc al
    cmp al, 'z' + 1
    jb .same
    mov al, 'a'
.same:
    cmp si, line + LINE_SIZE
    jb .next
    mov byte [line + 0x3d], 13
    pop si
    pop ax
    mov [line + 1 + si], al
    TEXT 'TAIL.EXE'
    mov [line_at + 2], ds
    mov [show_at + 2], ds
    kernel LoadModule, ds, last_text, ds, word parameters
    cmp ax, 32
    ja .done
    log "error", ax
.done:
    mov cx, 5                   ; until it has gone
.wait:
    push cx
    kernel OldYield
    pop cx
    loop .wait
    ret

%macro SHOW 0
    logm " 80h", es, 0x80, 0x20
    logm " A0h", es, 0xa0, 0x20
    logm " C0h", es, 0xc0, 0x20
    logm " E0h", es, 0xe0, 0x20
%endmacro
started:
    SHOW
    kernel InitTask
    log " InitTask BX", bx
    SHOW
    kernel WaitEvent, 0
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
LINE_SIZE equ 0xa0
parameters: dw 0
line_at: dw line, 0
show_at: dw show, 0
    dd 0
show: dw 2, 1
line: times LINE_SIZE db 0
MODULE_END
