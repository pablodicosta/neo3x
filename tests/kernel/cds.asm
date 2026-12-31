; SPDX-License-Identifier: GPL-2.0-or-later
; The CD-ROM drive D:, with a CD and empty: what MSCDEX, DOS and KERNEL say, and what
; the drive answers to requests such as those of MCICDA.DRV. Without the box for errors.
%define MODULE 'CDS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "ask.inc"
%include "drives.inc"

%macro LOG_CARRY 0
    sbb ax, ax
    neg ax
    log '    carry', ax
%endmacro
%macro MSCDEX 3                 ; AX, BX, CX
    mov bx, %2
    mov cx, %3
    mov ax, %1
    clc
    int 0x2f
    mov si, ax
    note %strcat('INT 2Fh ', %str(%1), ' for ', %str(%3))
    LOG_CARRY
%endmacro
; A question to the drive: its number, how long its block is, and how much of that is logged
%macro QUESTION 4               ; title, number, length, how much
    note %1
    mov al, %2
    mov cx, %3
    call question
    logm '    block', es, 64, %4
%endmacro
%macro COMMAND 2                ; title, number
    note %1
    mov al, %2
    call command
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel SetErrorMode, 1
    kernel GetDriveType, 3
    log 'GetDriveType 3', ax
    kernel GetDriveType, 4
    log 'GetDriveType 4', ax
    mov ah, 0x1a
    mov dx, area
    int 0x21
    kernel GlobalDosAlloc, dword 512
    mov [selector], ax
    mov [real_segment], dx

    MSCDEX 0x1500, 0, 0
    log '    drives', bx
    log '    the first', cx
    MSCDEX 0x150b, 0, 3
    log '    mark', bx
    test si, si
    setnz al
    mov ah, 0
    log '    is it one?', ax
    MSCDEX 0x150b, 0, 2
    log '    is it one?', si
    MSCDEX 0x150c, 0, 3
    log '    version', bx
    MSCDEX 0x150e, 0, 9
    log '    error', si
    MSCDEX 0x1512, 0, 3
    log '    error', si
    mov es, [selector]          ; the letters, by the addresses of real mode
    mov byte [es:0], 0xff
    mov word [registers + 0x1c], 0x150d
    mov word [registers + 0x10], 0
    call simulate
    logm 'letters', es, 0, 1

    mov dl, 4
    mov ax, 0x3600
    int 0x21
    log 'sectors in a cluster', ax
    log '    free', bx
    log '    bytes in a sector', cx
    log '    clusters', dx
    mov bx, 4
    dos 'can be changed', 0x4408
    mov bx, 4
    mov ax, 0x4409
    int 0x21
    log 'on a network', dx
    mov bx, 4
    mov cx, 0x860
    mov dx, buffer
    dos 'parameters', 0x440d
    push ds
    mov dl, 4
    mov ax, 0x3200
    int 0x21
    pop ds
    log 'block', ax
    mov cx, 8
    dos 'the label', 0x4e00, 'D:\*.*'
    logs '    it', ds, word area + 30
    logm '    attributes', ds, word area + 21, 1
    mov cx, 0x3f
    dos 'files', 0x4e00, 'D:\*.*'
    call list
    mov cx, 0x10
    dos 'files in SUB', 0x4e00, 'D:\SUB\*.*'
    call list
    mov dx, block
    mov ax, 0x1100
    int 0x21
    log 'label by a block', ax
    logm '    it', ds, word area + 8, 12
    dos 'attributes', 0x4300, 'D:\HELLO.TXT'
    log '    they', cx
    dos 'change directory', 0x3b00, 'D:\SUB'
    mov dl, 4
    mov si, buffer
    dos 'directory', 0x4700
    logs '    it', ds, word buffer
    dos 'root', 0x3b00, 'D:\'
    mov dl, 3
    mov ah, 0x0e
    int 0x21
    mov ah, 0x19
    int 0x21
    mov ah, 0
    log 'drive', ax
    mov dl, 2
    mov ah, 0x0e
    int 0x21
    dos 'a missing file', 0x3d00, 'D:\MISSING.TXT'
    dos 'in a missing directory', 0x3d00, 'D:\NODIR\MISSING.TXT'
    dos 'open only for writing', 0x3d01, 'D:\HELLO.TXT'
    dos 'open for both', 0x3d02, 'D:\HELLO.TXT'
    mov bx, ax
    dos_value 'information', 0x4400
    mov ax, 0x440a
    int 0x21
    log 'on a network', dx
    mov cx, 30
    mov dx, buffer
    dos_value 'read', 0x3f00
    logm '    it', ds, word buffer, 10
    dos 'time', 0x5700
    log '    time', cx
    log '    date', dx
    mov cx, 3
    dos 'write', 0x4000
    dos 'close', 0x3e00
    call write
    TEXT 'D:\HELLO.TXT'
    kernel OpenFile, ds, last_text, ds, word reopen, 0x4000 ; OF_EXIST
    logm 'OpenFile: length, hard disk, error', ds, word reopen, 4
    logs '    path', ds, word reopen + 8

    call questions
    QUESTION 'is it another?', 9, 2, 2
    CHANGE_CD 'none'
    call questions
    dos 'change directory', 0x3b00, 'D:\'
    mov cx, 8
    dos 'the label', 0x4e00, 'D:\*.*'
    mov cx, 0x10
    dos 'files', 0x4e00, 'D:\*.*'
    dos 'open', 0x3d00, 'D:\HELLO.TXT'
    mov cx, 0
    dos 'create', 0x3c00, 'D:\NEW.TXT'
    dos 'make a directory', 0x3900, 'D:\MADE'
    note 'end'
    mov ax, 0x4c00
    int 0x21

list:
    jc .none
.next:
    logs '    name', ds, word area + 30
    logm '    attributes, time, date, size', ds, word area + 21, 9
    mov ah, 0x4f
    int 0x21
    jnc .next
    log '    the end', ax
.none:
    ret

write:
    mov cx, 0
    dos 'create', 0x3c00, 'D:\NEW.TXT'
    mov cx, 0
    dos 'create over a file', 0x3c00, 'D:\HELLO.TXT'
    dos 'make a directory', 0x3900, 'D:\MADE'
    dos 'remove a directory', 0x3a00, 'D:\SUB'
    dos 'delete', 0x4100, 'D:\HELLO.TXT'
    mov cx, 0
    dos 'change attributes', 0x4301, 'D:\HELLO.TXT'
    push ds
    pop es
    TEXT 'D:\MOVED.TXT'
    mov di, last_text
    dos 'rename', 0x5600, 'D:\HELLO.TXT'
    ret

; Those that QEMU's drive can answer; it plays no sound.
questions:
    QUESTION 'loudness', 4, 9, 9
    QUESTION 'size of a sector', 7, 4, 4
    QUESTION 'size of the CD', 8, 5, 1
    jne .empty
    logm '    it', es, 65, 4
    QUESTION 'the tracks', 10, 7, 7
    mov byte [track], 1
    QUESTION 'track 1', 11, 7, 7
    mov byte [track], 2
    QUESTION 'track 2', 11, 7, 1
.empty:
    QUESTION 'its number in shops', 14, 11, 1
    QUESTION 'no such question', 16, 11, 1
    COMMAND 'play data', 132
    COMMAND 'stop', 133
    COMMAND 'go on', 136
    COMMAND 'seek', 131
    ret

; The header is at 0 of the block below 1 MB, the block of a question at 64.
clear:
    mov es, [selector]
    pusha
    xor di, di
    mov cx, 256
    xor ax, ax
    cld
    rep stosw
    popa
    ret
question:                       ; AL which, CX the length of its block; the zero flag if it was answered
    call clear
    mov byte [es:0], 26
    mov byte [es:2], 3
    mov [es:64], al
    cmp al, 11
    jne .no_track
    mov al, [track]
    mov [es:65], al
.no_track:
    mov word [es:14], 64
    mov dx, [real_segment]
    mov [es:16], dx
    mov [es:18], cx
    jmp request
command:
    call clear
    mov byte [es:0], 26
    mov [es:2], al
    mov dword [es:18], 10
request:
    mov word [registers + 0x1c], 0x1510
    mov word [registers + 0x10], 0
    mov word [registers + 0x18], 3
    call simulate
    log '    status', word [es:3]
    cmp word [es:3], 0x100
    ret
simulate:                       ; INT 2Fh in real mode, with ES as the block
    pusha
    push es
    push ds
    pop es
    mov ax, [real_segment]
    mov [registers + 0x22], ax
    mov word [registers + 0x20], 0x202
    mov dword [registers + 0x2e], 0
    mov di, registers
    mov ax, 0x0300
    mov bx, 0x2f
    mov cx, 0
    int 0x31
    pop es
    popa
    ret
SEGMENT_AGAIN 2
selector: dw 0
real_segment: dw 0
track: db 0
registers: times 64 db 0
block: db 0xff, 0, 0, 0, 0, 0, 8, 4, '???????????'
    times 30 db 0
area: times 128 db 0
reopen: times 136 db 0
buffer: times 256 db 0
MODULE_END
