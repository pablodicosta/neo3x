; SPDX-License-Identifier: GPL-2.0-or-later
; What programs use to format and copy disks: INT 21h 440Dh, the formatting functions of the
; BIOS, its table for floppy drives, and DOS's block of a drive. Without the box for errors.
%define MODULE 'TRACKS'
%define SEGMENT_ROOM 0x8000
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "ask.inc"
%include "drives.inc"

%macro DRIVE 3                  ; title, function for drives (440Dh), its block
    mov bx, 1
    mov cx, 0x800 | %2
    mov dx, %3
    dos %1, 0x440d
%endmacro
%macro BIOS 2-5 1, 79 << 8 | 1, 1 << 8 ; title, function, sectors, CX, DX; ES:BX is set already
    mov ax, (%2) << 8 | %3
    mov cx, %4
    mov dx, %5
    int 0x13
    call log_bios
    db %1, 0
%endmacro
%macro TRACK 3                  ; head, cylinder, what it is for (the special function)
    mov byte [track], %3
    mov word [track + 1], %1
    mov word [track + 3], %2
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel SetErrorMode, 1
    mov [whole + 11], ds
    CHANGE_DISK 'work'
    mov ax, 0x351e
    int 0x21
    inc bx                      ; the first byte is another one in every PC
    logm 'table of the BIOS', es, bx, 10
    mov al, [es:bx + 3]
    mov [es:bx + 3], al
    note 'it can be written'

    call identify
    call format
    push ds
    mov ah, 0x32
    mov dl, 1
    int 0x21
    cbw
    mov cx, ds
    pop ds
    log 'block', ax
    mov es, cx
    logm '    it begins', es, bx, 19
    mov word [es:bx + 0x1d], 2
    note 'it can be written'
    push ds
    pop es
    mov word [buffer], 0
    mov al, 0
    mov bx, buffer
    mov cx, 1
    mov dx, 0
    int 0x25
    pop dx
    mov si, buffer + 11
    push bp
    mov bp, answer
    push ds
    pop es
    mov ah, 0x53
    int 0x21
    pop bp
    logm 'block made from the sector', ds, word answer, 24

    CHANGE_DISK 'locked'
    call identify
    TRACK 1, 79, 0
    DRIVE 'verify it', 0x62, track
    DRIVE 'write a track', 0x41, whole
    DRIVE 'read it', 0x61, whole
    call sum
    CHANGE_DISK 'none'
    call identify
    call format
    CHANGE_DISK 'back'
    note 'C:'
    mov bx, 3
    mov cx, 0x868
    mov dx, answer
    dos 'kind of the disk', 0x440d
    mov bx, 3
    mov cx, 0x862
    mov dx, track
    dos 'verify', 0x440d
    mov word [buffer + 510], 0  ; its first sector, which File Manager takes for a new disk
    mov al, 2
    mov bx, buffer
    mov cx, 1
    mov dx, 0
    int 0x25
    pop dx
    log 'first sector, as on a small disk', ax
    mov ax, ds
    mov [packet + 8], ax
    mov al, 2
    mov bx, packet
    mov cx, 0xffff
    int 0x25
    pop dx
    sbb ax, ax
    log 'by a packet: carry', ax
    logm '    the start of its code', ds, word buffer, 1
    logm '    bytes in a sector', ds, word buffer + 11, 2
    logm '    a number follows', ds, word buffer + 0x26, 1
    logm '    its end', ds, word buffer + 510, 2
    note 'end'
    mov ax, 0x4c00
    int 0x21

; What a disk is, and whether it may be used
identify:
    mov word [answer], 0
    DRIVE 'kind of the disk', 0x68, answer
    logm '    it', ds, word answer, 2
    mov byte [answer + 1], 7
    DRIVE 'may it be used', 0x67, answer
    logm '    it', ds, word answer, 2
    ret

format:
    mov byte [layout], 0
    DRIVE 'parameters', 0x60, layout
    mov byte [layout], 5
    mov word [layout + 38], 18
    mov di, layout + 40
    push ds
    pop es
    mov ax, 1
.sector:
    stosw
    push ax
    mov ax, 512
    stosw
    pop ax
    inc ax
    cmp ax, 18
    jbe .sector
    DRIVE 'set them', 0x40, layout
    TRACK 1, 79, 1
    DRIVE 'can it be formatted so', 0x42, track
    logm '    it', ds, word track, 1
    TRACK 1, 79, 0
    DRIVE 'write a track', 0x41, whole
    DRIVE 'format it', 0x42, track
    call read
    TRACK 1, 79, 0
    DRIVE 'verify it', 0x62, track
    TRACK 1, 80, 0
    DRIVE 'format one too many', 0x42, track
    TRACK 2, 79, 0
    DRIVE 'on a third side', 0x42, track
    mov cx, 512 * 18
    mov di, buffer
    push ds
    pop es
    mov al, 0x5a
    rep stosb
    mov word [whole + 3], 78
    DRIVE 'write a track', 0x41, whole
    mov byte [buffer], 0
    DRIVE 'read it', 0x61, whole
    call sum
    mov word [whole + 7], 2     ; two sectors from number 17 on
    mov word [whole + 5], 16
    mov byte [buffer + 1023], 1
    DRIVE 'read a part', 0x61, whole
    call sum
    mov word [whole + 5], 17
    DRIVE 'read beyond the end', 0x61, whole
    mov word [whole + 5], 0
    mov word [whole + 7], 18

    BIOS 'the drive', 0x15, 0xff, 0, 0
    push ds
    pop es
    mov di, fields
    mov ax, 79 | 1 << 8
    mov bx, 1 | 2 << 8
.field:
    stosw
    xchg ax, bx
    stosw
    xchg ax, bx
    inc bl
    cmp bl, 18
    jbe .field
    mov bx, fields
    BIOS 'format', 5, 18
    mov bx, buffer
    BIOS 'verify', 4, 18
    call read
    ret

; Whether all bytes of the track are the same
read:
    push ds
    pop es
    mov word [buffer], 0x1234
    mov bx, buffer
    BIOS 'read', 2, 18
    mov di, buffer
    mov al, [di]
    mov cx, 512 * 18
    repe scasb
    log '    bytes that are not as the first', cx
    ret
sum:
    mov si, buffer
    mov cx, 512 * 18
    mov dx, 0
.add:
    lodsb
    mov ah, 0
    add dx, ax
    loop .add
    log '    sum', dx
    ret
; The string behind the call, whether it worked, and AH
log_bios:
    pop si
    pushf
    push ax
    push es
    push ds
    push ds
    pop es
    push cs
    pop ds
    push di
    mov di, line
.copy:
    lodsb
    stosb
    test al, al
    jnz .copy
    pop di
    pop ds
    pop es
    pop ax
    popf
    push si
    pushf
    push ax
    logs 'BIOS', ds, word line
    pop ax
    popf
    pushf
    sbb cx, cx
    shr ax, 8
    log '    carry', cx
    jcxz .no_error              ; each BIOS has its own for an empty drive
    jmp .done
.no_error:
    log '    AH', ax
.done:
    popf
    ret
SEGMENT_AGAIN 2
line: times 64 db 0
answer: times 64 db 0
packet: dw 0, 0, 1, buffer, 0
track: times 5 db 0
whole: db 0                     ; a track that is read or written
    dw 1, 79, 0, 18, buffer, 0
layout: times 40 + 4 * 20 db 0
fields: times 4 * 20 db 0
buffer: times 512 * 18 db 0
MODULE_END
