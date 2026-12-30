; SPDX-License-Identifier: GPL-2.0-or-later
; A picture that Object Packager wrapped up opens in Paintbrush with a double
; click. Paintbrush gets the file's name in its command line.
%define MODULE 'UNPACK'
%include "session.inc"
    START_SESSION
    PROGRAM 'PACKAGER.EXE'
    PRESS 'alt-f i'             ; Import
    TYPE 'C:\WINDOWS\ARCADE.BMP'
    PRESS 'enter'
    PRESS 'alt-e k'             ; Copy Package
    PRESS 'alt-f x'
    PROGRAM 'WRITE.EXE'
    MOVE_ACTIVE 0, 0
    PRESS 'alt-e p'             ; Paste
    PAUSE 10
    DOUBLE_CLICK 30, 60
    PAUSE 40
    MOVE_ACTIVE 0, 0
    TAKE_PICTURE 'painted'
    PRESS 'alt-f x'             ; Paintbrush
    PAUSE 10
    PRESS 'alt-f x'             ; Write, without saving
    PRESS 'n'
    END_SESSION
MODULE_END
