; SPDX-License-Identifier: GPL-2.0-or-later
; For programs that end Windows and go on after its next start: C:\STEP.TXT has a
; byte for each start. Needs log.inc.
%macro WHICH_START 0            ; AX: 1 for the first one
    call which_start
%endmacro
%macro LAST_START 0             ; so that the next run begins again
    mov dx, step_file
    mov ah, 0x41
    int 0x21
%endmacro
which_start:
    mov dx, step_file
    mov ax, 0x3d02
    int 0x21
    jnc .open
    xor cx, cx
    mov ah, 0x3c
    int 0x21
.open:
    mov bx, ax
    xor cx, cx
    xor dx, dx
    mov ax, 0x4202
    int 0x21
    push ax
    mov dx, step_file
    mov cx, 1
    mov ah, 0x40
    int 0x21
    mov ah, 0x3e
    int 0x21
    pop ax
    inc ax
    ret
SEGMENT_AGAIN 2
step_file: db 'C:\STEP.TXT', 0
SEGMENT_AGAIN 1
