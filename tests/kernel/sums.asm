; SPDX-License-Identifier: GPL-2.0-or-later
; Reads two files of drive A: or, with -DDRIVE='D', of another one: their lengths and the sums of their bytes.
%define MODULE 'SUMS'
%ifndef DRIVE
%define DRIVE 'A'
%endif
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%macro SUM 1
    TEXT %strcat(DRIVE, ':\', %1)
    mov dx, last_text
    call sum
    logd %strcat(%1, ' length'), word [length + 2], word [length]
    log %strcat(%1, ' sum'), si
%endmacro
start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel SetErrorMode, 1
    SUM 'BIG.BIN'
    SUM 'SUB\DEEP.TXT'
    mov ax, 0x4c00
    int 0x21
sum:
    mov dword [length], 0
    xor si, si
    mov ax, 0x3d00
    int 0x21
    jc .done
    mov bx, ax
.again:
    mov cx, 777                 ; pieces that fit no sector
    mov dx, buffer
    mov ah, 0x3f
    int 0x21
    jc .done
    test ax, ax
    jz .end
    movzx ecx, ax
    add [length], ecx
    mov di, buffer
.byte:
    movzx dx, byte [di]
    add si, dx
    inc di
    loop .byte
    jmp .again
.end:
    mov ah, 0x3e
    int 0x21
.done:
    ret
SEGMENT_AGAIN 2
length: dd 0
buffer: times 777 db 0
MODULE_END
