; SPDX-License-Identifier: GPL-2.0-or-later
; INT 31h in 386 Enhanced mode: what the program `dpmi` leaves out, because it crashes the
; original in Standard mode, and what there is only here.
%define MODULE 'HOST386'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro DPMI 2                   ; title, function: logs AX and whether it failed
    mov ax, %2
    clc
    int 0x31
    pushf
    log %1, ax
    popf
    sbb ax, ax
    log '    carry', ax
%endmacro
%macro HANDLE 0                 ; of the memory, for the next call
    mov si, [handle]
    mov di, [handle + 2]
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    note 'selectors'
    xor cx, cx
    DPMI '0000h, none', 0x0000
    mov cx, 1
    mov ax, 0
    int 0x31
    mov [selector], ax
    mov bx, ax
    DPMI '0001h', 0x0001
    mov bx, [selector]
    DPMI '0001h again', 0x0001
    xor bx, bx
    DPMI '0001h of 0', 0x0001
    mov bx, 0xffff
    DPMI '0001h of FFFFh, which nobody had', 0x0001
    mov cx, 1
    DPMI '000Dh, this selector', 0x000d

    note 'memory'
    mov bx, 1
    xor cx, cx
    mov ax, 0x0501
    int 0x31
    jc near .end
    mov [handle], si
    mov [handle + 2], di
    mov bx, 2
    xor cx, cx
    HANDLE
    DPMI '0503h, 128 KB in place of 64', 0x0503
    mov [handle], si
    mov [handle + 2], di
    DPMI '0504h', 0x0504
    DPMI '0506h', 0x0506
    mov di, 0x1000
    xor si, si
    DPMI '0702h', 0x0702
    DPMI '0703h', 0x0703
    HANDLE
    DPMI '0502h', 0x0502
    push ds
    pop es
    mov di, numbers
    mov ax, 0x0500
    int 0x31
    mov eax, [numbers]          ; the largest block in bytes, then in pages
    mov ebx, eax
    shr ebx, 12
    cmp ebx, [numbers + 4]
    sete cl
    mov ch, 0
    log '0500h tells whole pages', cx
    mov bx, 0x1000
    DPMI '0100h, below 1 MB', 0x0100
    log '    BX', bx

    note 'others'
    DPMI '0401h', 0x0401
    DPMI '0A00h', 0x0a00
    DPMI '0B11h', 0x0b11
    DPMI '0D00h', 0x0d00
    DPMI '0E00h, the coprocessor', 0x0e00
    DPMI '1234h', 0x1234
.end:
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
selector: dw 0
handle: dd 0
numbers: times 12 dd 0
MODULE_END
