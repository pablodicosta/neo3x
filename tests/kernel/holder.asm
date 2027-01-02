; SPDX-License-Identifier: GPL-2.0-or-later
; The other program of SHARES: it has C:\SHARED.TMP open, with the mode of its command line (two
; digits), until C:\STOP.TMP is there. An L behind it: with a lock on the bytes 10 to 19.
%define MODULE 'HOLDER'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
start:
    kernel InitTask
    mov al, [es:bx]
    mov ah, [es:bx + 1]
    mov cl, [es:bx + 2]
    mov [lock_too], cl
    sub ax, 0x3030
    shl al, 4
    or al, ah
    push ax
    kernel WaitEvent, 0
    kernel SetErrorMode, 1
    pop ax
    mov ah, 0x3d
    mov dx, name
    int 0x21
    mov [handle], ax
    jnc .open
    log '  the holder got', ax
.open:
    cmp byte [lock_too], 'L'
    jne .wait
    mov bx, ax
    mov ax, 0x5c00
    xor cx, cx
    mov dx, 10
    xor si, si
    mov di, 10
    int 0x21
.wait:
    kernel Yield
    mov ax, 0x4300
    mov dx, stop
    int 0x21
    jc .wait
    mov ax, 0x4c00
    int 0x21
SEGMENT_AGAIN 2
name: db 'C:\SHARED.TMP', 0
stop: db 'C:\STOP.TMP', 0
handle: dw 0
lock_too: db 0
MODULE_END
