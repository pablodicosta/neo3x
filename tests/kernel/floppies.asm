; SPDX-License-Identifier: GPL-2.0-or-later
; Drive A: with a disk, with another one, with none, and with one that is
; write-protected: what DOS, KERNEL and the BIOS say. Without the box for errors.
%define MODULE 'FLOPPIES'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "ask.inc"
%include "drives.inc"

%macro KIND 1
    kernel GetDriveType, %1
    log %strcat('GetDriveType ', %str(%1)), ax
%endmacro
%macro LOG_CARRY 0
    sbb ax, ax
    neg ax
    log '    carry', ax
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel SetErrorMode, 1
    KIND 0
    KIND 1
    KIND 2
    KIND 25
    kernel GetTempDrive, 'A'
    log 'GetTempDrive', ax
    kernel GetTempDrive, 0x80 | 'A'
    log 'GetTempDrive, this one', ax
    mov ah, 0x1a
    mov dx, area
    int 0x21
    CHANGE_DISK 'first'
    call look
    CHANGE_DISK 'second'
    call look
    CHANGE_DISK 'none'
    call look
    call write
    CHANGE_DISK 'locked'
    call write
    dos 'open for writing', 0x3d01, 'A:\HELLO.TXT'
    mov bx, ax
    dos 'close', 0x3e00
    CHANGE_DISK 'back'
    note 'end'
    mov ax, 0x4c00
    int 0x21

; The number of the drive and what is on its disk
look:
    mov dl, 1
    mov ax, 0x3600
    int 0x21
    log 'sectors in a cluster', ax
    cmp ax, -1
    je .empty
    log '    free', bx
    log '    bytes in a sector', cx
    log '    clusters', dx
.empty:
    mov bx, 1
    dos_value 'can be changed', 0x4408
    mov bx, 1
    mov ax, 0x4409
    int 0x21
    and dx, 0x1000
    log 'on a network', dx
    mov byte [buffer], 0
    call parameters
    mov byte [buffer], 1
    call parameters
    push ds
    mov dl, 1
    mov ax, 0x3200
    int 0x21
    pop ds
    log 'block', ax
    mov cx, 8
    dos 'the label', 0x4e00, 'A:\*.*'
    jc .no_label
    logs '    it', ds, word area + 30
.no_label:
    mov cx, 0x10
    dos 'files', 0x4e00, 'A:\*.*'
    jc .listed
.next:
    logs '    name', ds, word area + 30
    logm '    attributes', ds, word area + 21, 1
    logm '    size', ds, word area + 26, 4
    mov ah, 0x4f
    int 0x21
    jnc .next
    log '    the end', ax
.listed:
    mov dx, block
    mov ax, 0x1100
    int 0x21
    log 'label by a block', ax
    cmp al, 0
    jne .no_block
    logm '    it', ds, word area + 8, 12
.no_block:
    dos 'change directory', 0x3b00, 'A:\SUB'
    call directory
    dos 'open by the directory', 0x3d00, 'A:DEEP.TXT'
    jc .not_open
    mov bx, ax
    dos 'close', 0x3e00
.not_open:
    dos 'root', 0x3b00, 'A:\'
    mov dl, 0
    mov ah, 0x0e
    int 0x21
    mov ah, 0x19
    int 0x21
    mov ah, 0
    log 'drive', ax
    dos 'a file on it', 0x4300, 'HELLO.TXT'
    dos 'a missing one', 0x4300, 'MISSING.TXT'
    dos 'in a missing directory', 0x3d00, 'NODIR\HELLO.TXT'
    mov dl, 2
    mov ah, 0x0e
    int 0x21
    call directory
    dos 'open', 0x3d00, 'A:\HELLO.TXT'
    jc .not_there
    mov bx, ax
    dos_value 'information', 0x4400
    mov cx, 30
    mov dx, buffer
    dos_value 'read', 0x3f00
    logm '    it', ds, word buffer, 8
    dos 'close', 0x3e00
.not_there:
    TEXT 'A:\HELLO.TXT'
    kernel OpenFile, ds, last_text, ds, word reopen, 0x4000 ; OF_EXIST
    cmp ax, -1
    je .no_file
    note 'OpenFile finds it'
    logm '    length, hard disk, error', ds, word reopen, 4
    logs '    path', ds, word reopen + 8
.no_file:
    log 'error of OpenFile', word [reopen + 2]
    TEXT 'A:\NONE.DLL'
    kernel LoadLibrary, ds, last_text
    log 'LoadLibrary', ax
    TEXT 'A:\NONE.EXE'
    kernel WinExec, ds, last_text, 1
    log 'WinExec', ax
    mov al, 0                   ; the first sector, from DOS and from the BIOS
    mov bx, buffer
    mov cx, 1
    mov dx, 0
    int 0x25
    pop dx
    LOG_CARRY
    push ds
    pop es
    mov word [buffer], 0
    mov ax, 0x0201
    mov bx, buffer
    mov cx, 1
    mov dx, 0
    int 0x13
    LOG_CARRY
    logm 'first sector', ds, word buffer, 11
    ret

parameters:
    mov bx, 1
    mov cx, 0x860
    mov dx, buffer
    dos 'parameters', 0x440d
    jc .none
    logm '    they', ds, word buffer, 28
.none:
    ret
directory:
    mov dl, 1
    mov si, buffer
    dos 'directory', 0x4700
    jc .none
    logs '    it', ds, word buffer
.none:
    ret

write:
    mov cx, 0
    dos 'create', 0x3c00, 'A:\NEW.TXT'
    mov cx, 0
    dos 'create new', 0x5b00, 'A:\NEW.TXT'
    dos 'make a directory', 0x3900, 'A:\MADE'
    TEXT 'A:\NEW.TXT'
    kernel _lcreat, ds, last_text, 0
    log '_lcreat', ax
    ret
SEGMENT_AGAIN 2
block: db 0xff, 0, 0, 0, 0, 0, 8, 1, '???????????'
    times 30 db 0
area: times 128 db 0
reopen: times 136 db 0
buffer: times 512 db 0
MODULE_END
