; SPDX-License-Identifier: GPL-2.0-or-later
; What SHARE adds to DOS: who may open a file that is open already, in this program or in
; another one (HOLDER), and locks on parts of a file. In a row of results is one for each
; mode 00 01 02, 10 11 12, .. 42: 0, the error, or s for a sharing violation.
%define MODULE 'SHARES'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro HELD 1                   ; another program has the file open with this mode
    TEXT %strcat('HOLDER.EXE ', %1)
    mov dx, last_text
    call hold
%endmacro
%macro DOS 1+                   ; title: the error, and what 59h says of it
    clc
    int 0x21
    call result
    call show
    db %1, 0
%endmacro
%macro PART 3                   ; 0 to lock or 1 to unlock, from, count
    mov ax, 0x5c00 | %1
    xor cx, cx
    mov dx, %2
    xor si, si
    mov di, %3
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel SetErrorMode, 1      ; no box
    mov ax, 0x1000
    int 0x2f
    mov ah, 0
    log 'INT 2Fh 1000h', ax
    call make

    note 'opened in this program'
    mov word [file], name
    mov byte [first], 0
.first:
    mov ah, 0x3d
    mov al, [first]
    mov dx, name
    int 0x21
    mov [handle], ax
    mov al, [first]
    mov ah, 0
    log ' with', ax
    call row
    mov bx, [handle]
    mov ah, 0x3e
    int 0x21
    mov al, [first]
    call next
    mov [first], al
    cmp al, 0x50
    jb .first

%macro HELD_ROW 1
    note %strcat(' with ', %1)
    HELD %1
    call row
    call release
%endmacro
    note 'opened in another program'
    HELD_ROW '00'
    HELD_ROW '02'
    HELD_ROW '12'
    HELD_ROW '20'
    HELD_ROW '22'
    HELD_ROW '32'
    HELD_ROW '40'
    HELD_ROW '42'
    note 'the same with a file that is read-only'
    mov cx, 1
    call set_attributes
    HELD_ROW '00'
    HELD_ROW '20'
    HELD_ROW '40'
    xor cx, cx
    call set_attributes
    note 'this program itself'
    mov word [file], own
    call row
    mov word [file], name
    note 'modes that there are not'
    mov ax, 0x3d52
    mov dx, name
    DOS ' 52h'
    call close_it
    mov ax, 0x3d03
    mov dx, name
    DOS ' 03h'
    call close_it
    mov ax, 0x3dc2
    mov dx, name
    DOS ' C2h, not for children'
    call close_it

    note 'while another has it open with 42'
    HELD '42'
    call others
    call release
    note 'while another has it open with 00'
    HELD '00'
    call others
    call release
    note 'while nobody has it open'
    call others

    note 'two handles of one file that was opened once'
    call make
    mov ax, 0x3d12
    mov dx, name
    int 0x21
    mov [handle], ax
    mov bx, ax
    mov ah, 0x45
    int 0x21
    mov [other], ax
    mov bx, [handle]
    mov ah, 0x3e
    int 0x21
    mov ax, 0x3d42
    mov dx, name
    DOS ' one is closed: open'
    mov bx, [other]
    mov ah, 0x3e
    int 0x21
    mov ax, 0x3d42
    mov dx, name
    DOS ' both are closed'
    call close_it

    note 'locks'
    mov ax, 0x3d42
    mov dx, name
    int 0x21
    mov [handle], ax
    mov ax, 0x3d42
    mov dx, name
    int 0x21
    mov [other], ax
    mov bx, [handle]
    PART 0, 10, 10
    DOS ' bytes 10 to 19'
    mov bx, [other]
    PART 0, 19, 1
    DOS ' byte 19, by the other handle'
    log '  class and action', word [class]
    mov bx, [other]
    PART 0, 20, 1
    DOS ' byte 20, by the other'
    mov bx, [handle]
    PART 0, 10, 10
    DOS ' 10 to 19 again, by the same'
%macro MOVE_BYTES 3             ; title, handle, 3Fh or 40h with the count from byte 5 on
    mov bx, [%2]
    call at_5
    mov bx, [%2]
    mov cx, %3 & 0xff
    mov dx, buffer
    mov ah, %3 >> 8
    DOS %1
%endmacro
    MOVE_BYTES ' the other reads up to it', other, 0x3f05
    MOVE_BYTES ' the other reads one of them', other, 0x3f06
    log '  class and action', word [class]
    mov bx, [other]
    mov ax, 0x4201
    xor cx, cx
    xor dx, dx
    int 0x21
    log '  its place', ax
    MOVE_BYTES ' the other writes one of them', other, 0x4006
    MOVE_BYTES ' the same reads one of them', handle, 0x3f06
    mov bx, [handle]
    PART 1, 10, 5
    DOS ' unlock a half'
    mov bx, [other]
    PART 1, 10, 10
    DOS ' unlock, by the other'
    mov bx, [handle]
    PART 1, 10, 10
    DOS ' unlock'
    mov bx, [handle]
    PART 1, 10, 10
    DOS ' unlock again'
    mov bx, [handle]
    PART 0, 1000, 50
    DOS ' behind the end of the file'
    mov bx, [handle]
    PART 2, 1, 1
    DOS ' 5C02h'
    mov bx, 77
    PART 0, 1, 1
    DOS ' of no file'
    mov bx, [handle]
    mov ah, 0x3e
    int 0x21
    mov bx, [other]
    PART 0, 1000, 50
    DOS ' closed: the other can have it'
    mov bx, [other]
    mov ah, 0x3e
    int 0x21
    note 'locked by another program'
    HELD '42L'
    mov ax, 0x3d42
    mov dx, name
    int 0x21
    mov [handle], ax
    MOVE_BYTES ' read one of them', handle, 0x3f06
    call release
    MOVE_BYTES ' after its end', handle, 0x3f06
    mov bx, [handle]
    mov ah, 0x3e
    int 0x21
    mov ah, 0x41
    mov dx, name
    int 0x21
    mov ax, 0x4c00
    int 0x21

others:
    mov ah, 0x41
    mov dx, name
    DOS ' delete'
    call make
    push ds
    pop es
    mov ah, 0x56
    mov dx, name
    mov di, renamed
    DOS ' rename'
    push ds
    pop es
    mov ah, 0x56
    mov dx, renamed
    mov di, name
    int 0x21
    mov ax, 0x4301
    mov cx, 0x20
    mov dx, name
    DOS ' set the attributes'
    mov ah, 0x5b
    xor cx, cx
    mov dx, name
    DOS ' create a new one'
    mov ax, 0x6c00
    mov bx, 0x42
    xor cx, cx
    mov dx, 0x12
    mov si, name
    DOS ' 6C00h, in its place'
    call close_it
    mov ah, 0x3c
    xor cx, cx
    mov dx, name
    DOS ' create'
    cmp word [carry], 0
    jne .refused
    push word [code]
    mov ax, 0x3d42
    mov dx, name
    DOS '  then open with 42'
    call close_it
    mov ax, 0x3d00
    mov dx, name
    DOS '  with 00'
    call close_it
    pop bx
    mov ah, 0x3e
    int 0x21
.refused:
    ret

set_attributes:
    mov ax, 0x4301
    mov dx, name
    int 0x21
    ret
close_it:                       ; what was opened last, if it was
    cmp word [carry], 0
    jne .no
    mov bx, [code]
    mov ah, 0x3e
    int 0x21
.no:
    ret
make:                           ; the file, with 100 bytes
    mov ah, 0x3c
    xor cx, cx
    mov dx, name
    int 0x21
    jc .no
    mov bx, ax
    mov ah, 0x40
    mov cx, 100
    mov dx, name
    int 0x21
    mov ah, 0x3e
    int 0x21
.no:
    ret
at_5:
    mov ax, 0x4200
    xor cx, cx
    mov dx, 5
    int 0x21
    ret
hold:
    push dx
    mov ah, 0x41
    mov dx, stop
    int 0x21
    pop dx
    kernel WinExec, ds, dx, 7
    cmp ax, 32
    jae .started
    log 'WinExec', ax
.started:
    mov si, 10
.again:
    kernel Yield
    dec si
    jnz .again
    ret
release:
    mov ah, 0x3c
    xor cx, cx
    mov dx, stop
    int 0x21
    mov bx, ax
    mov ah, 0x3e
    int 0x21
.again:
    kernel Yield
    TEXT 'HOLDER'
    kernel GetModuleHandle, ds, last_text
    test ax, ax
    jnz .again
    mov ah, 0x41
    mov dx, stop
    int 0x21
    ret

result:                         ; AX and the flags go to [code] and [carry], of 59h to [extended] and [class]
    mov [code], ax
    mov word [extended], 0
    mov word [carry], 0
    jnc .fine
    inc word [carry]
    pusha
    push ds
    push es
    mov ah, 0x59
    xor bx, bx
    int 0x21
    pop es
    pop ds
    mov [extended], ax
    mov [class], bx
    popa
.fine:
    ret
show:                           ; the title is behind the call
    pop si
    push ds
    pop es
    mov di, title
.copy:
    cs lodsb
    stosb
    test al, al
    jnz .copy
    push si
    cmp word [carry], 0
    jne .error
    push ds
    pop es
    mov di, title
    logs '', es, di
    ret
.error:
    push ds
    pop es
    mov di, title
    logs 'FAILS', es, di
    log '  error', word [code]
    log '  59h', word [extended]
    ret
row:                            ; opens [file] in all ways
    mov di, line
    mov byte [mode], 0
.column:
    mov ah, 0x3d
    mov al, [mode]
    mov dx, [file]
    clc
    int 0x21
    call result
    mov al, '0'
    cmp word [carry], 0
    je .open
    mov al, [code]
    add al, '0'
    cmp word [extended], 0x20
    jne .put
    mov al, 's'
    jmp .put
.open:
    push ax
    call close_it
    pop ax
.put:
    push ds
    pop es
    stosb
    mov al, [mode]
    call next
    mov [mode], al
    cmp al, 0x50
    jb .column
    mov byte [di], 0
    push ds
    pop es
    mov di, line
    logs '  ', es, di
    ret
next:                           ; AL: 0, 1, 2, 10h, 11h ..
    inc al
    mov ah, al
    and ah, 15
    cmp ah, 3
    jb .done
    add al, 13
.done:
    ret

SEGMENT_AGAIN 2
name: db 'C:\SHARED.TMP', 0
renamed: db 'C:\OTHER.TMP', 0
stop: db 'C:\STOP.TMP', 0
own: db 'C:\WINDOWS\SHARES.EXE', 0
file: dw 0
first: db 0
mode: db 0
handle: dw 0
other: dw 0
code: dw 0
carry: dw 0
extended: dw 0
class: dw 0
line: times 20 db 0
title: times 60 db 0
buffer: times 40 db 0
MODULE_END
