; SPDX-License-Identifier: GPL-2.0-or-later
; File Manager with a floppy and a CD: their icons, labels, folders and sizes.
%define MODULE 'DISKBAR'
%include "session.inc"
    START_SESSION
    CHANGE_DISK 'first'
    PROGRAM 'WINFILE.EXE'
    MOVE_ACTIVE 0, 0
    PRESS 'ctrl-a'
    PAUSE 20
    TAKE_PICTURE 'floppy'
    PRESS 'down right'          ; its folder SUB
    PAUSE 10
    PRESS 'enter'
    PAUSE 10
    TAKE_PICTURE 'folder'
    PRESS 'ctrl-d'
    PAUSE 20
    TAKE_PICTURE 'cd'
    PRESS 'alt-v'               ; View, All File Details
    PRESS 'a'
    PAUSE 10
    TAKE_PICTURE 'cddetails'
    PRESS 'alt-v'
    PRESS 'n'
    CHANGE_DISK 'second'
    PRESS 'ctrl-a'
    PAUSE 20
    PRESS 'f5'                  ; Refresh
    PAUSE 20
    TAKE_PICTURE 'changed'
    CHANGE_DISK 'back'
    PRESS 'alt-f4'
    note 'end'
    mov ax, 0x4c00
    int 0x21
MODULE_END
