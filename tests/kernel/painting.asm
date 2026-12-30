; SPDX-License-Identifier: GPL-2.0-or-later
; Someone draws a picture in Paintbrush, saves it, and opens it again.
%define MODULE 'PAINTING'
%include "session.inc"

; Places on the screen, with Paintbrush's window in the corner
%define BOX_TOOL 20, 215
%define BALL_TOOL 49, 275
%define FILL_TOOL 20, 151
%define LINE_TOOL 49, 185
%define TEXT_TOOL 49, 91
%define BLACK 152, 389
%define RED 220, 373
%define YELLOW 253, 373
%define BLUE 355, 373

    START_SESSION
    PROGRAM 'PBRUSH.EXE'
    MOVE_ACTIVE 0, 0
    CLICK BOX_TOOL
    DRAG 120, 100, 250, 180
    CLICK RED
    CLICK BALL_TOOL
    DRAG 300, 100, 401, 201
    CLICK YELLOW
    CLICK FILL_TOOL
    CLICK 180, 140
    CLICK BLUE
    CLICK LINE_TOOL
    DRAG 450, 100, 560, 260
    CLICK BLACK
    CLICK TEXT_TOOL
    CLICK 120, 250
    TYPE 'Paint'
    CLICK LINE_TOOL
    TAKE_PICTURE 'paint'
    PRESS 'alt-f a'
    MOVE_ACTIVE 80, 60
    PRESS 'alt-t 1 tab'         ; 16 colours, as the original's screen has
    TAKE_PICTURE 'types'
    PRESS 'alt-f a alt-t 1 alt-n'
    TYPE 'c:\test.bmp'
    PRESS 'enter'
    PRESS 'alt-f4'
    PROGRAM 'PBRUSH.EXE C:\TEST.BMP'
    MOVE_ACTIVE 0, 0
    CLICK LINE_TOOL
    TAKE_PICTURE 'loaded'
    PRESS 'alt-f4'

    LOG_FILE 'C:\TEST.BMP'
    END_SESSION
MODULE_END
