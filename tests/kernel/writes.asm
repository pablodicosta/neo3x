; SPDX-License-Identifier: GPL-2.0-or-later
; Writing to the disk in drive A:: files, folders, attributes and the label, until the disk
; and its root folder are full, and single sectors. Without the box for errors.
%define MODULE 'WRITES'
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

%macro FREE 0
    call free_clusters
%endmacro
%macro SHOW 1-2 0x17            ; what a folder says about a file
    TEXT %1
    mov dx, last_text
    mov cx, %2
    note %strcat('  ', %1)
    call show
%endmacro
%macro CREATE 2-3 0x3c00        ; file, attributes, function: BX is its handle
    mov cx, %2
    dos %strcat('create ', %1), %3, %1
    mov bx, ax
%endmacro
%macro OPEN 2
    dos %strcat('open ', %1), 0x3d00 | %2, %1
    mov bx, ax
%endmacro
%macro WRITE 1                  ; so many bytes
    mov cx, %1
    mov dx, pattern
    dos_value %strcat('  write ', %str(%1)), 0x4000
%endmacro
%macro SEEK 1
    mov cx, (%1) >> 16
    mov dx, (%1) & 0xffff
    mov ax, 0x4200
    int 0x21
%endmacro
%macro CLOSE 0
    dos '  close', 0x3e00
%endmacro
%macro RENAME 2
    push ds
    pop es
    TEXT %2
    mov di, last_text
    dos %strcat('rename ', %1, ' to ', %2), 0x5600, %1
%endmacro
%macro SECTORS 3                ; title, interrupt, buffer: the last one of a disk with 1.44 MB
    mov al, 0
    mov bx, %3
    mov cx, 1
    mov dx, 2879
    int %2
    pop dx
    jnc %%fine
    log %strcat(%1, ': error'), ax
    jmp %%done
%%fine:
    note %strcat(%1, ': works')
%%done:
%endmacro
%macro BIOS 3                   ; title, function, buffer: the same one
    push ds
    pop es
    mov ax, %2 << 8 | 1
    mov bx, %3
    mov cx, 79 << 8 | 18
    mov dx, 1 << 8
    int 0x13
    jnc %%fine
    mov al, 0
    log %strcat(%1, ': error'), ax
    jmp %%done
%%fine:
    note %strcat(%1, ': works')
%%done:
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel SetErrorMode, 1
    push ds
    pop es
    mov di, pattern
    mov cx, PATTERN
.fill:
    mov ax, di
    imul ax, 37
    shr ax, 3
    stosb
    loop .fill
    mov ah, 0x1a
    mov dx, area
    int 0x21

    CHANGE_DISK 'work'
    FREE
    CREATE 'A:\NEW.TXT', 0
    WRITE 600
    CLOSE
    SHOW 'A:\NEW.TXT'
    FREE
    OPEN 'A:\NEW.TXT', 2
    SEEK 10
    WRITE 5
    SEEK 590
    WRITE 1500
    CLOSE
    SHOW 'A:\NEW.TXT'
    call contents
    FREE
    OPEN 'A:\NEW.TXT', 1
    SEEK 100
    WRITE 0
    CLOSE
    SHOW 'A:\NEW.TXT'
    call contents
    FREE
    OPEN 'A:\NEW.TXT', 1
    SEEK 9000
    WRITE 0
    WRITE 7
    CLOSE
    SHOW 'A:\NEW.TXT'
    FREE
    OPEN 'A:\NEW.TXT', 0
    WRITE 3
    CLOSE
    CREATE 'A:\NEW.TXT', 0, 0x5b00
    CREATE 'A:\NEW.TXT', 2
    CLOSE
    SHOW 'A:\NEW.TXT'
    FREE
    CREATE 'A:\NODIR\NEW.TXT', 0
    CREATE 'A:\SUB', 0
    CREATE 'A:\', 0
    CREATE 'A:\B*.TXT', 0
    CREATE 'A:\LONGERNAME.TEXT', 0
    WRITE 12
    CLOSE
    SHOW 'A:\LONGERNA.TEX'

    dos 'make a folder', 0x3900, 'A:\MADE'
    dos 'again', 0x3900, 'A:\MADE'
    dos 'with the name of a file', 0x3900, 'A:\NEW.TXT'
    dos 'in a missing one', 0x3900, 'A:\NODIR\MADE'
    dos 'in it', 0x3900, 'A:\MADE\DEEP'
    SHOW 'A:\MADE\*.*'
    SHOW 'A:\MADE\DEEP\*.*'
    FREE
    RENAME 'A:\NEW.TXT', 'A:\MADE\OTHER.TXT'
    SHOW 'A:\MADE\OTHER.TXT'
    SHOW 'A:\NEW.TXT'
    RENAME 'A:\MADE\OTHER.TXT', 'A:\HELLO.TXT'
    RENAME 'A:\MADE\OTHER.TXT', 'A:\NODIR\X.TXT'
    RENAME 'A:\MISSING.TXT', 'A:\X.TXT'
    RENAME 'A:\MADE\OTHER.TXT', 'A:\MADE\OTHER.TXT'
    RENAME 'A:\MADE', 'A:\RENAMED'
    RENAME 'A:\RENAMED\DEEP', 'A:\DEEP'
    SHOW 'A:\RENAMED\*.*'
    RENAME 'A:\HELLO.TXT', 'C:\HELLO.TXT'
    dos 'remove a folder that is not empty', 0x3a00, 'A:\RENAMED'
    dos 'change directory', 0x3b00, 'A:\RENAMED\DEEP'
    dos 'remove that one', 0x3a00, 'A:\RENAMED\DEEP'
    dos 'the root again', 0x3b00, 'A:\'
    dos 'remove it then', 0x3a00, 'A:\RENAMED\DEEP'
    dos 'remove a file as a folder', 0x3a00, 'A:\HELLO.TXT'
    dos 'remove the root', 0x3a00, 'A:\'
    dos 'remove a missing one', 0x3a00, 'A:\NODIR'
    FREE

    mov cx, 1
    dos 'read-only', 0x4301, 'A:\HELLO.TXT'
    SHOW 'A:\HELLO.TXT'
    OPEN 'A:\HELLO.TXT', 1
    CREATE 'A:\HELLO.TXT', 0
    dos 'delete it', 0x4100, 'A:\HELLO.TXT'
    RENAME 'A:\HELLO.TXT', 'A:\HALLO.TXT'
    mov cx, 0x26
    dos 'hidden', 0x4301, 'A:\HALLO.TXT'
    SHOW 'A:\HALLO.TXT'
    mov cx, 0x10
    dos 'a folder', 0x4301, 'A:\HALLO.TXT'
    SHOW 'A:\HALLO.TXT'
    dos 'delete a folder', 0x4100, 'A:\SUB'
    mov cx, 2
    dos 'a hidden folder', 0x4301, 'A:\SUB'
    SHOW 'A:\SUB'
    mov cx, 0
    dos 'of a missing file', 0x4301, 'A:\MISSING.TXT'
    dos 'delete it', 0x4100, 'A:\HALLO.TXT'
    dos 'delete a hidden folder', 0x4100, 'A:\SUB'
    dos 'delete a missing file', 0x4100, 'A:\HALLO.TXT'
    FREE

    SHOW 'A:\*.*', 8
    CREATE 'A:\ANOTHER.LBL', 8
    SHOW 'A:\*.*', 8
    mov dx, old_label
    mov ax, 0x1300
    int 0x21
    mov ah, 0
    log 'delete the label', ax
    SHOW 'A:\*.*', 8
    mov dx, old_label
    mov ax, 0x1300
    int 0x21
    mov ah, 0
    log 'again', ax
    CREATE 'A:\THIRD.LBL', 8
    CLOSE
    SHOW 'A:\*.*', 8
    mov dx, renamed_label
    mov ax, 0x1700
    int 0x21
    mov ah, 0
    log 'rename it', ax
    SHOW 'A:\*.*', 8
    mov dx, old_label
    mov ax, 0x1300
    int 0x21
    mov ah, 0
    log 'delete it', ax
    mov dx, new_label
    mov ax, 0x1600
    int 0x21
    mov ah, 0
    log 'make a label', ax
    SHOW 'A:\*.*', 8

    OPEN 'A:\SUB\DEEP.TXT', 2
    mov cx, 0x6000
    mov dx, 0x1a21
    dos 'its time', 0x5701
    CLOSE
    SHOW 'A:\SUB\DEEP.TXT'
    logm '    time', ds, word area + 22, 4

    SECTORS 'write a sector', 0x26, pattern
    SECTORS 'read it', 0x25, buffer
    call same
    BIOS 'the BIOS writes it', 3, pattern + 100
    BIOS 'the BIOS reads it', 2, buffer
    call same_further
    BIOS 'the BIOS looks at it', 4, buffer

    CHANGE_DISK 'small'
    FREE
    CREATE 'A:\BIG.BIN', 0
    SEEK 720000
    WRITE 0
    FREE
    WRITE 3000
    CLOSE
    SHOW 'A:\BIG.BIN'
    FREE
    CREATE 'A:\BIG.BIN', 0
    SEEK 728000                 ; then there are two free clusters
    WRITE 0
    WRITE 3000
    FREE
    WRITE 1000
    CLOSE
    SHOW 'A:\BIG.BIN'
    FREE
    CREATE 'A:\BIG.BIN', 0
    SEEK 800000                 ; more than the disk has
    WRITE 0
    CLOSE
    SHOW 'A:\BIG.BIN'
    FREE
    CREATE 'A:\BIG.BIN', 0
    SEEK 700000
    WRITE 0
    CLOSE
    SHOW 'A:\BIG.BIN'
    FREE
    OPEN 'A:\BIG.BIN', 1
    mov cx, 0
    mov dx, 0
    mov ax, 0x4202
    int 0x21
.more:                          ; until the disk is full
    mov cx, 3000
    mov dx, pattern
    mov ah, 0x40
    int 0x21
    jc .full
    cmp ax, 3000
    je .more
.full:
    sbb cx, cx
    log 'when it is full', ax
    log '    carry', cx
    WRITE 10
    CLOSE
    SHOW 'A:\BIG.BIN'
    FREE
    CREATE 'A:\EMPTY.TXT', 0
    WRITE 10
    CLOSE
    SHOW 'A:\EMPTY.TXT'
    dos 'make a folder', 0x3900, 'A:\MADE'
    dos 'delete', 0x4100, 'A:\BIG.BIN'
    FREE
    dos 'make a folder', 0x3900, 'A:\MADE'
    mov word [numbered], many_in_root
    call make_many
    FREE
    dos 'another folder', 0x3900, 'A:\MADE2'
    FREE
    mov word [numbered], many_in_folder
    call make_many
    FREE
    SHOW 'A:\MADE\F0149.TMP'
    SHOW 'A:\F0100.TMP'
    dos 'delete one', 0x4100, 'A:\F0050.TMP'
    CREATE 'A:\AGAIN.TMP', 0
    CLOSE
    CREATE 'A:\AGAIN2.TMP', 0
    CHANGE_DISK 'back'
    note 'end'
    mov ax, 0x4c00
    int 0x21

free_clusters:
    push bx
    mov dl, 1
    mov ax, 0x3600
    int 0x21
    log 'free', bx
    pop bx
    ret
show:
    mov ah, 0x4e
    int 0x21
    jnc .next
    log '    error', ax
    ret
.next:
    logs '    name', ds, word area + 30
    logm '    attributes', ds, word area + 21, 1
    logm '    size', ds, word area + 26, 4
    mov ah, 0x4f
    int 0x21
    jnc .next
    ret
; How long A:\NEW.TXT is, and a sum of it
contents:
    mov dx, new_file
    mov ax, 0x3d00
    int 0x21
    mov bx, ax
    mov cx, PATTERN
    mov dx, buffer
    mov ah, 0x3f
    int 0x21
    log 'read', ax
    mov cx, ax
    mov ah, 0x3e
    int 0x21
    mov si, buffer
    mov dx, 0
    jcxz .done
.add:
    lodsb
    mov ah, 0
    rol dx, 1
    add dx, ax
    loop .add
.done:
    log '    sum', dx
    ret
same_further:
    mov si, pattern + 100
    jmp same.compare
same:
    mov si, pattern
.compare:
    push ds
    pop es
    mov di, buffer
    mov cx, 512
    repe cmpsb
    log '    bytes that differ', cx
    mov word [buffer], 0
    ret
; Up to 150 empty files, whose names have a number; how many, and the error
make_many:
    mov word [count], 0
.next:
    mov ax, [count]
    mov cx, 3
    mov di, [numbered]
    add di, [di]
.digit:
    xor dx, dx
    mov bx, 10
    div bx
    add dl, '0'
    mov [di], dl
    dec di
    loop .digit
    mov dx, [numbered]
    add dx, 2
    xor cx, cx
    mov ah, 0x3c
    int 0x21
    jc .failed
    mov bx, ax
    mov ah, 0x3e
    int 0x21
    inc word [count]
    cmp word [count], 150
    jb .next
    mov ax, 0
.failed:
    log 'files', word [count]
    log '    error', ax
    ret
SEGMENT_AGAIN 2
new_file: db 'A:\NEW.TXT', 0
many_in_root: dw 9              ; where its last digit is
    db 'A:\F0000.TMP', 0
many_in_folder: dw 14
    db 'A:\MADE\F0000.TMP', 0
old_label: db 0xff, 0, 0, 0, 0, 0, 8, 1, '???????????'
    times 30 db 0
new_label: db 0xff, 0, 0, 0, 0, 0, 8, 1, 'FRESH LABEL'
    times 30 db 0
renamed_label: db 0xff, 0, 0, 0, 0, 0, 8, 1, '???????????'
    times 5 db 0
    db 'LAST LABEL '
    times 30 db 0
numbered: dw 0
count: dw 0
area: times 128 db 0
PATTERN equ 4000
buffer: times PATTERN db 0
pattern: times PATTERN + 612 db 0
MODULE_END
