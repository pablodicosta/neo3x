; SPDX-License-Identifier: GPL-2.0-or-later
; Stands in for USER, and for GDI: a queue of 8 messages, as a program has it, and one
; window, 1234h. Nothing is logged but the messages that are dispatched.
%ifndef MODULE
%define MODULE 'USER'
%endif
%define LIBRARY
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"
MOST equ 8
WM_QUIT equ 0x12

%macro ENTER 0                  ; DS: our data; the last argument is at BP + 6
    push bp
    mov bp, sp
    push ds
    push si
    push di
    push es
    MOV_SEGMENT ax, 2
    mov ds, ax
%endmacro
%macro LEAVE_WITH 1             ; bytes of arguments; AX is the result
    pop es
    pop di
    pop si
    pop ds
    pop bp
    retf %1
%endmacro

start:
    mov ax, 1
    retf

    EXPORT 6, 'POSTQUITMESSAGE', post_quit
post_quit:                      ; pascal (code)
    ENTER
    mov ax, [bp + 6]
    mov [quit_code], ax
    mov word [quits], 1
    LEAVE_WITH 2

    EXPORT 47, 'ISWINDOW', is_window
is_window:                      ; pascal (window)
    ENTER
    xor ax, ax
    cmp word [bp + 6], 0x1234
    sete al
    LEAVE_WITH 2

    EXPORT 109, 'PEEKMESSAGE', peek_message
peek_message:                   ; pascal (place, window, first, last, take it)
    ENTER
    les di, [bp + 14]
    cld
    cli                         ; messages are posted between two instructions
    cmp word [count], 0
    je .none
    mov si, messages
    mov cx, 5
    rep movsw
    dec word [count]
    push es
    push ds                     ; the others move up
    pop es
    mov si, messages + 10
    mov di, messages
    mov cx, 5 * (MOST - 1)
    rep movsw
    pop es
    sti
    mov ax, 1
    jmp .done
.none:
    sti
    xor ax, ax
    cmp [quits], ax
    je .done
    mov [quits], ax
    mov word [es:di + 2], WM_QUIT
    mov ax, [quit_code]
    mov [es:di + 4], ax
    mov ax, 1
.done:
    LEAVE_WITH 12

    EXPORT 110, 'POSTMESSAGE', post_message
post_message:                   ; pascal (window, message, word, double word), also from interrupts
    ENTER
    xor ax, ax
    cmp word [bp + 14], 0x1234
    jne .done
    cmp word [count], MOST
    je .done
    mov bx, [count]
    imul bx, 10
%assign i 0
%rep 5                          ; as in a MSG: window, message, word, low and high word
    mov ax, [bp + 14 - i * 2 - (i == 3) * 2 + (i == 4) * 2]
    mov [messages + bx + i * 2], ax
    %assign i i + 1
%endrep
    inc word [count]
    mov ax, 1
.done:
    LEAVE_WITH 10

    EXPORT 113, 'TRANSLATEMESSAGE', translate_message
translate_message:              ; pascal (place)
    xor ax, ax
    retf 4

    EXPORT 114, 'DISPATCHMESSAGE', dispatch_message
dispatch_message:               ; pascal (place)
    ENTER
    les di, [bp + 6]
    log 'dispatched', word [es:di + 2]
    LEAVE_WITH 4
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
count: dw 0
quits: dw 0
quit_code: dw 0
messages: times 5 * (MOST + 1) dw 0
MODULE_END
