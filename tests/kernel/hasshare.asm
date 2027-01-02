; SPDX-License-Identifier: GPL-2.0-or-later
; Whether SHARE is there: without it nobody can lock a part of a file. Makes a file in the drive DRIVE.
%define MODULE 'HASSHARE'
%ifndef DRIVE
  %define DRIVE 'C'
%endif
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
start:
    kernel InitTask
    kernel WaitEvent, 0
    mov ah, 0x3c
    xor cx, cx
    mov dx, name
    int 0x21
    mov bx, ax
    mov ax, 0x5c00
    xor cx, cx
    xor dx, dx
    xor si, si
    mov di, 1
    int 0x21
    sbb ax, ax
    inc ax
    log 'SHARE is there', ax
    mov ax, 0x4c00
    int 0x21
SEGMENT_AGAIN 2
name: db DRIVE, ':\LOCKED.TMP', 0
MODULE_END
