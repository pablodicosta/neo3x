; SPDX-License-Identifier: GPL-2.0-or-later
; File Manager at work on floppies: another label, formatting one, and copying one to another.
%define MODULE 'DISKWORK'
%include "session.inc"
%macro AWAIT_WINDOW 1           ; by its title; gives up after two minutes
    mov word [tries], 120
%%again:
    PAUSE 10
    TEXT %1
    user FindWindow, 0, 0, ds, last_text
    test ax, ax
    jnz %%there
    dec word [tries]
    jnz %%again
    note %strcat('no window ', %1)
%%there:
    PAUSE 10
%endmacro
%macro AWAIT_ITS_END 1
    mov word [tries], 120
%%again:
    PAUSE 10
    TEXT %1
    user FindWindow, 0, 0, ds, last_text
    test ax, ax
    jz %%gone
    dec word [tries]
    jnz %%again
    note %strcat('still there: ', %1)
%%gone:
    PAUSE 10
%endmacro

    START_SESSION
    CHANGE_DISK 'work'
    cmp byte [by_file], 0
    jne .starts_from_c
    call start_from_c
.starts_from_c:
    PROGRAM 'WINFILE.EXE'
    MOVE_ACTIVE 0, 0
    PRESS 'ctrl-a'
    PAUSE 20
    PRESS 'alt-d l'             ; Disk, Label Disk
    TYPE 'another'
    MOVE_ACTIVE 24, 40
    TAKE_PICTURE 'label'        ; which closes it
    PRESS 'alt-d l'
    TYPE 'another'
    PRESS 'enter'
    PAUSE 20
    TAKE_PICTURE 'labelled'
    PRESS 'alt-d f'             ; Disk, Format Disk
    PRESS 'alt-l'
    TYPE 'fresh'
    MOVE_ACTIVE 24, 40
    TAKE_PICTURE 'format'
    PRESS 'alt-d f'
    PRESS 'alt-l'
    TYPE 'fresh'
    MOVE_ACTIVE 24, 40
    PRESS 'enter'
    PAUSE 10
    MOVE_ACTIVE 96, 136
    TAKE_PICTURE 'sure'
    PRESS 'alt-y'
    AWAIT_WINDOW 'Format Complete'
    MOVE_ACTIVE 96, 136
    TAKE_PICTURE 'formatted'
    PRESS 'alt-n'
    PAUSE 20
    TAKE_PICTURE 'empty'
    CHANGE_DISK 'first'
    PRESS 'alt-d c'             ; Disk, Copy Disk
    ASK '@press enter'          ; all at once, because one of its boxes lets no other program run
    ASK '@wait 20'
    ASK '@press enter'          ; the first disk is in the drive
    ASK '@wait 150'             ; it reads it
    ASK '@disk work'
    ASK '@wait 5'
    ASK '@press enter'
    AWAIT_ANSWERS next_message
    AWAIT_ITS_END 'Copying Disk'
    PRESS 'f5'
    PAUSE 20
    TAKE_PICTURE 'diskcopy'
    dos 'its file', 0x4300, 'A:\SUB\DEEP.TXT'
    CHANGE_DISK 'back'
    PRESS 'alt-f4'
    note 'end'
    mov ax, 0x4c00
    int 0x21

; The reference PC starts from A:, and File Manager does not format such a disk. So DOS is told that it was C:, in
; its list of lists (INT 21h 52h, byte 43h), which only the real mode has.
start_from_c:
    push ds
    pop es
    mov ax, 0x300               ; DPMI: an interrupt of the real mode
    mov bx, 0x21
    mov cx, 0
    mov di, real_mode
    int 0x31
    jc .done
    mov ax, 2                   ; a selector for its segment
    mov bx, [real_mode + 34]
    int 0x31
    jc .done
    mov es, ax
    mov bx, [real_mode + 16]
    mov byte [es:bx + 0x43], 3
.done:
    ret
SEGMENT_AGAIN 2
tries: dw 0
real_mode: times 28 db 0        ; EAX is the last of these
    dd 0x5200
    times 18 db 0
MODULE_END
