; SPDX-License-Identifier: GPL-2.0-or-later
; Someone wraps up a file with Object Packager, pastes the package into Write,
; and opens it there, which starts Notepad with the file.
%define MODULE 'PACKAGES'
%include "session.inc"
    START_SESSION
    PROGRAM 'PACKAGER.EXE'
    MOVE_ACTIVE 0, 0
    TAKE_PICTURE 'packager'
    PRESS 'alt-f i'             ; Import
    TYPE 'C:\WINDOWS\WIN.INI'
    PRESS 'enter'
    TAKE_PICTURE 'imported'
    PRESS 'alt-e k'             ; Copy Package
    PRESS 'alt-f x'
    PROGRAM 'WRITE.EXE'
    MOVE_ACTIVE 0, 0
    PRESS 'alt-e p'             ; Paste
    PAUSE 10
    TAKE_PICTURE 'pasted'
    CLICK 30, 60                ; selects it
    TAKE_PICTURE 'selected'
    PRESS 'alt-e o'             ; Package Object
    TAKE_PICTURE 'menu'
    PRESS 'esc esc'             ; the picture closed one of the two menus
    PRESS 'alt-e o a'           ; Activate Contents
    PAUSE 30
    MOVE_ACTIVE 0, 0
    TAKE_PICTURE 'opened'
    PRESS 'alt-f x'             ; Notepad
    PAUSE 20
    TAKE_PICTURE 'closed'
    PRESS 'alt-f x'             ; Write, without saving
    PRESS 'n'
    END_SESSION
MODULE_END
