; SPDX-License-Identifier: GPL-2.0-or-later
; The boxes for an empty drive, a disk that is write-protected and a missing file, and
; what a program gets back after Cancel and Retry.
%define MODULE 'NODISK'
%include "session.inc"

%macro BOX 1                    ; asked before: a picture of the box, and Esc, which closes it
    ASK '@wait 12'
    ASK %strcat('@picture ', %1)
%endmacro
%macro LOPEN 2                  ; title, file
    TEXT %2
    kernel _lopen, ds, last_text, 0
    log %1, ax
    cmp ax, -1
    je %%none
    kernel _lclose, ax
%%none:
%endmacro
%macro OPEN_FILE 3              ; title, file, style
    TEXT %2
    kernel OpenFile, ds, last_text, ds, word reopen, %3
    log %1, ax
    log '    its error', word [reopen + 2]
%endmacro

    START_CLOCK
    CHANGE_CD 'none'
    BOX 'cdfree'
    mov dl, 4
    mov ah, 0x36
    int 0x21
    log 'free space of an empty CD-ROM drive', ax
    PAUSE 8
    BOX 'cdopen'
    dos 'open on it', 0x3d00, 'D:\HELLO.TXT'
    PAUSE 8

    CHANGE_DISK 'none'
    BOX 'open'
    LOPEN '_lopen, and Cancel', 'A:\HELLO.TXT'
    PAUSE 8
    ASK '@wait 12'
    ASK '@disk first'
    ASK '@wait 10'
    ASK '@press alt-r'
    LOPEN '_lopen, a disk and Retry', 'A:\HELLO.TXT'
    PAUSE 8
    dos 'then', 0x3d00, 'A:\HELLO.TXT'
    mov bx, ax
    dos 'close', 0x3e00
    CHANGE_DISK 'none'
    BOX 'dos'
    dos 'INT 21h, and Cancel', 0x3d00, 'A:\HELLO.TXT'
    PAUSE 8
    BOX 'exists'
    OPEN_FILE 'OpenFile', 'A:\HELLO.TXT', 0x4000 ; OF_EXIST
    PAUSE 8
    BOX 'exec'
    TEXT 'A:\SETUP.EXE'
    kernel WinExec, ds, last_text, 1
    log 'WinExec', ax
    PAUSE 8
    ASK '@wait 12'
    ASK '@picture missing'      ; Esc does not close this one
    ASK '@press enter'
    OPEN_FILE 'OpenFile that asks the user', 'C:\NOTHERE.TXT', 0x2000 ; OF_PROMPT
    PAUSE 8
    dos 'a drive that is not there', 0x3d00, 'Z:\HELLO.TXT'

    CHANGE_DISK 'locked'
    BOX 'create'
    TEXT 'A:\NEW.TXT'
    kernel _lcreat, ds, last_text, 0
    log '_lcreat on a protected disk', ax
    PAUSE 8
    dos 'reading it', 0x3d00, 'A:\HELLO.TXT'
    mov bx, ax
    dos 'close', 0x3e00

    kernel SetErrorMode, 1
    log 'the error mode was', ax
    CHANGE_DISK 'none'
    dos 'without a box', 0x3d00, 'A:\HELLO.TXT'
    CHANGE_DISK 'back'
    note 'end'
    mov ax, 0x4c00
    int 0x21
SEGMENT_AGAIN 2
reopen: times 136 db 0
MODULE_END
