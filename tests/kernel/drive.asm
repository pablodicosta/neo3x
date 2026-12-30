; SPDX-License-Identifier: GPL-2.0-or-later
; What File Manager and Control Panel ask DOS besides files: the label of drive
; C:, what kind of disk it is, and a clock that can be set.
%define MODULE 'DRIVE'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro log_carry 0
    sbb ax, ax
    neg ax
    log " carry", ax
%endmacro
%macro LABEL 2                  ; function, drive
    mov byte [block + 7], %2
    mov ah, %1
    mov al, 0
    mov dx, block
    int 0x21
    mov ah, 0
    log %strcat("function ", %str(%1), " for drive ", %str(%2)), ax
%endmacro
%macro DISK 1
    mov ax, 0x440d
    mov bx, %1
    mov cx, 0x0860
    mov dx, parameters
    int 0x21
    pushf
    jnc %%good
    log " error", ax
%%good:
    popf
    log_carry
%endmacro
%macro BLOCK 1                  ; drive
    push ds
    mov ax, 0x3277
    mov dl, %1
    clc                         ; it does not change the carry
    int 0x21
    mov cx, ds
    pop ds
    pushf
    log %strcat("block for drive ", %str(%1)), ax
    popf
    push ax
    log_carry
    pop ax
    cmp al, 0
    jne %%none
    lea si, [bx + 2]
    logm " bytes in a sector", cx, si, 2
    lea si, [bx + 6]
    logm " reserved, copies of the FAT, entries of the root", cx, si, 5
    lea si, [bx + 0x0f]
    logm " sectors of a FAT, the root", cx, si, 4
    lea si, [bx + 0x17]
    logm " medium", cx, si, 1
%%none:
%endmacro
%macro SET_DATE 3
    mov ah, 0x2b
    mov cx, %1
    mov dx, %2 << 8 | %3
    int 0x21
    mov ah, 0
    log %strcat("date ", %str(%1), " ", %str(%2), " ", %str(%3)), ax
    mov ah, 0x2a
    int 0x21
    mov ah, 0
    log " day of the week", ax
    log " year", cx
    log " month and day", dx
%endmacro
%macro LOG_TIME 2               ; a name and a word
    log %1, %2
    mov ah, 0x2c
    int 0x21
    log " hour and minute", cx
    mov dl, 0
    log " second", dx
%endmacro
%macro SET_TIME 3
    mov ah, 0x2d
    mov cx, %1 << 8 | %2
    mov dx, %3 << 8 | 50        ; and a half, because DOS counts in ticks
    int 0x21
    mov ah, 0
    LOG_TIME %strcat("time ", %str(%1), " ", %str(%2), " ", %str(%3)), ax
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0

    mov ah, 0x1a
    mov dx, area
    int 0x21
    LABEL 0x11, 3
    logm " its start", ds, word area, 8
    logm " the label", ds, word area + 8, 12
    logm " the size", ds, word area + 36, 4
    LABEL 0x12, 3
    mov byte [area + 8], 0
    LABEL 0x11, 0
    logm " the label", ds, word area + 8, 12
    LABEL 0x11, 9

    mov byte [parameters], 1
    note "disk 3"
    DISK 3
    log " special", word [parameters]
    log " attributes", word [parameters + 2]
    log " bytes in a sector", word [parameters + 7]
    log " copies of the FAT", word [parameters + 12]
    mov al, [parameters + 17]
    mov ah, 0
    log " medium", ax
    note "disk 0"
    DISK 0
    log " attributes", word [parameters + 2]
    note "disk 9"
    DISK 9

    BLOCK 3
    BLOCK 0
    BLOCK 9

    SET_DATE 1992, 4, 6
    SET_TIME 10, 11, 12
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    log " hour in the BIOS' clock", word [es:0x6e]
    SET_DATE 1992, 13, 6
    SET_DATE 1992, 2, 29
    SET_DATE 1993, 2, 29
    SET_DATE 1979, 12, 31
    SET_TIME 24, 0, 0
    SET_TIME 23, 59, 50

    ; DOS takes its time from the BIOS' ticks.
TICKS_AT_12_34_30 equ 824216
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    mov dword [es:0x6c], TICKS_AT_12_34_30
    LOG_TIME "time from the ticks", word 0
    SET_TIME 23, 59, 50

    ; A file gets the time of this clock.
    TEXT 'C:\CLOCK.TXT'
    mov dx, last_text
    xor cx, cx
    mov ah, 0x3c
    int 0x21
    mov bx, ax
    mov ah, 0x40
    mov cx, 5
    mov dx, last_text
    int 0x21
    mov ah, 0x3e
    int 0x21
    mov dx, last_text
    mov cx, 0
    mov ah, 0x4e
    int 0x21
    log "its date", word [area + 0x18]
    mov ax, [area + 0x16]
    mov cl, 5
    shr ax, cl
    log "its hour and minute", ax
    mov dx, last_text
    mov ah, 0x41
    int 0x21
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
block: db 0xff, 0, 0, 0, 0, 0, 8, 3, '???????????'
    times 25 db 0
area: times 64 db 0
parameters: times 64 db 0
MODULE_END
