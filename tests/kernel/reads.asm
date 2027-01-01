; SPDX-License-Identifier: GPL-2.0-or-later
; Reading into a block that is smaller than what is asked for, but large enough for what the
; file has: INT 21h and _lread. Only what is read needs room.
%define MODULE 'READS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%macro AGAIN 1                  ; to this place of the file
    mov bx, [handle]
    xor cx, cx
    mov dx, %1
    mov ax, 0x4200
    int 0x21
%endmacro
%macro LOG_RESULT 1
    pushf
    log %1, ax
    popf
    sbb ax, ax
    neg ax
    log '    carry', ax
%endmacro
start:
    kernel InitTask
    kernel WaitEvent, 0
    TEXT 'C:\READS.TMP'
    mov dx, last_text
    xor cx, cx
    mov ah, 0x3c
    int 0x21
    mov [handle], ax
    mov bx, ax
    mov cx, 100
    mov dx, contents
    mov ah, 0x40
    int 0x21
    kernel GlobalAlloc, 0x42, dword 128
    or ax, 1
    mov [block], ax

    AGAIN 0
    push ds
    mov ds, [block]
    xor dx, dx
    mov cx, 0x2000
    mov ah, 0x3f
    int 0x21
    pop ds
    LOG_RESULT '8 KB wanted, 100 bytes there'
    logm '    the first', [block], 0, 4
    AGAIN 0
    push ds
    mov ds, [block]
    mov dx, 28                  ; they just fit
    mov cx, 0xffff
    mov ah, 0x3f
    int 0x21
    pop ds
    LOG_RESULT 'up to the last byte of the block'
    logm '    the last', [block], 124, 4
    AGAIN 100
    push ds
    mov ds, [block]
    mov dx, 120
    mov cx, 0x1000
    mov ah, 0x3f
    int 0x21
    pop ds
    LOG_RESULT 'at the end of the file'
    AGAIN 0
    kernel _lread, [handle], [block], 0, 0x2000
    log '_lread', ax
    mov bx, [handle]
    mov ah, 0x3e
    int 0x21
    TEXT 'C:\READS.TMP'
    mov dx, last_text
    mov ah, 0x41
    int 0x21
    mov ax, 0x4c00
    int 0x21
SEGMENT_AGAIN 2
handle: dw 0
block: dw 0
contents:
%assign i 1
%rep 100
    db i
    %assign i i + 1
%endrep
MODULE_END
