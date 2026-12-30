; SPDX-License-Identifier: GPL-2.0-or-later
; How a test program asks for input or a picture of the screen: with a line that
; begins with "@", to COM1 (tools/w31run.py) or, on neo3x, to C:\INPUT.TXT
; (programs.py).
;   ASK '@keys 1E 9E'
%macro ASK 1
    TEXT %1, 13, 10
    mov dx, last_text
    call ask
%endmacro

; Waits until all that was asked for has been given: tests/kernel/programs.py makes
; C:\SERVED.TXT longer by a byte for each. On the original (COM1) nothing says so.
; `idle` is a function that waits a little and lets the other programs run.
%macro AWAIT_ANSWERS 1          ; idle
%%again:
    call are_answered
    jnc %%done
    call %1
    jmp %%again
%%done:
%endmacro
are_answered:                   ; carry: not yet
    cmp byte [by_file], 0
    je .done                    ; which clears the carry
    TEXT 'C:\SERVED.TXT'
    mov dx, last_text
    mov ax, 0x3d00
    int 0x21
    jc .done
    mov bx, ax
    xor cx, cx
    xor dx, dx
    mov ax, 0x4202
    int 0x21
    push ax
    mov ah, 0x3e
    int 0x21
    pop ax
    cmp ax, [asked]
.done:
    ret
SEGMENT_AGAIN 2
asked: dw 0
by_file: db 0
SEGMENT_AGAIN 1

; Writes the text at DS:DX to COM1, or to C:\INPUT.TXT when the BIOS data say
; that there is no such port.
ask:
    inc word [asked]
    mov di, dx
    push ds
    pop es
    mov cx, -1
    xor al, al
    cld
    repne scasb
    not cx
    dec cx
    push cx
    push dx
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    cmp word [es:0], 0
    je .no_port
    TEXT 'COM1'
    mov dx, last_text
    mov ax, 0x3d01
    int 0x21
    jnc .opened
.no_port:
    mov byte [by_file], 1
    TEXT 'C:\INPUT.TXT'
    mov dx, last_text
    mov ax, 0x3d01
    int 0x21
    jnc .append
    xor cx, cx
    mov ah, 0x3c
    int 0x21
.append:
    mov bx, ax
    xor cx, cx
    xor dx, dx
    mov ax, 0x4202
    int 0x21
    mov ax, bx
.opened:
    mov bx, ax
    pop dx
    pop cx
    mov ah, 0x40
    int 0x21
    mov ah, 0x3e
    int 0x21
    ret
