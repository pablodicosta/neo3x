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

; Writes the text at DS:DX to COM1, or to C:\INPUT.TXT when the BIOS data say
; that there is no such port.
ask:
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
