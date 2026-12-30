; SPDX-License-Identifier: GPL-2.0-or-later
; Someone looks at Clock, sets it, and plays Solitaire, whose cards depend on the
; second in which it starts.
%define MODULE 'GAMES'
%include "session.inc"
    START_SESSION

    SET_CLOCK 10, 11, 5
    PROGRAM 'CLOCK.EXE'         ; it waits for the next second: the clock has to go on
    PRESS 'alt-s s'             ; without seconds
    TAKE_PICTURE 'clock'
    PRESS 'alt-s d'
    TAKE_PICTURE 'digital'
    PRESS 'alt-f4'

    HOLD_CLOCK 10, 11, 5
    PROGRAM 'SOL.EXE'
    MOVE_ACTIVE 0, 0
    TAKE_PICTURE 'sol'
    CLICK 50, 100               ; the stock
    TAKE_PICTURE 'turned'
    PRESS 'alt-g d'             ; deals again
    TAKE_PICTURE 'dealt'
    PRESS 'alt-f4'
    RELEASE_CLOCK

    LOG_FILE 'C:\WINDOWS\CLOCK.INI'
    END_SESSION
MODULE_END
