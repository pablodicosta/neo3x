; SPDX-License-Identifier: GPL-2.0-or-later
; Starts Program Manager and programs that come with Windows, and asks for keys
; and for pictures of the screen, which has to have 640x480 pixels.
%define MODULE 'DESKTOP'
%include "session.inc"
    START_CLOCK

    PROGRAM 'PROGMAN.EXE'
    TAKE_PICTURE 'progman'
    PRESS 'alt-f'
    TAKE_PICTURE 'menu'
    PRESS 'esc'                 ; the picture's Esc closed the menu, this one leaves the bar
    PRESS 'alt-w 2'             ; the second group
    PRESS 'alt-w t'             ; beside each other
    TAKE_PICTURE 'groups'
    VISIT 'CALC.EXE', 'calc'
    VISIT 'CONTROL.EXE', 'control'
    VISIT 'CHARMAP.EXE', 'charmap'
    PROGRAM 'WINMINE.EXE'       ; the last one: Esc makes it an icon
    TAKE_PICTURE 'winmine'
    PRESS 'alt-f4'              ; so this ends Program Manager
    note "end"
    mov ax, 0x4c00
    int 0x21
MODULE_END
