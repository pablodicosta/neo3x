; SPDX-License-Identifier: GPL-2.0-or-later
; Someone changes settings in Control Panel: colours, the desktop, the mouse, the
; keyboard, the country, the date. Then comes the WIN.INI that this makes.
%define MODULE 'PANEL'
%include "session.inc"

%macro DIALOG 2                 ; its letter in the menu Settings, the picture
    PRESS %strcat('alt-s ', %1)
    MOVE_ACTIVE 24, 40
    TAKE_PICTURE %2
%endmacro

    START_SESSION
    HOLD_CLOCK 10, 11, 5
    PROGRAM 'CONTROL.EXE'
    MOVE_ACTIVE 0, 0
    DIALOG 'c', 'color'
    DIALOG 'f', 'fonts'
    DIALOG 'p', 'ports'
    DIALOG 'm', 'mouse'
    DIALOG 'k', 'keyboard'
    DIALOG 't', 'date'
    DIALOG 'r', 'printers'
    DIALOG 'i', 'intl'
    DIALOG 'v', 'drivers'
    DIALOG 's', 'sound'
    DIALOG 'd', 'desk'          ; the last one: it makes the caret blink again, and shows how
    PRESS 'alt-s c'
    TYPE 'h'
    PRESS 'enter'
    TAKE_PICTURE 'hotdog'
    PRESS 'alt-s i'
    TYPE 'g'                    ; Germany
    PRESS 'enter'
    PRESS 'alt-s d alt-f'
    TYPE 'arcade.bmp'
    PRESS 'enter'
    PAUSE 20                    ; it writes WIN.INI
    PRESS 'alt-s t'
    MOVE_ACTIVE 24, 40
    TAKE_PICTURE 'german'
    PRESS 'alt-f4'
    RELEASE_CLOCK
    LOG_FILE 'C:\WINDOWS\WIN.INI'
    END_SESSION
MODULE_END
