; SPDX-License-Identifier: GPL-2.0-or-later
; Someone writes: a text in Notepad and one in Write, cards in Cardfile, an
; appointment in Calendar. Then come the files that they saved.
%define MODULE 'WRITING'
%include "session.inc"
    START_SESSION

    PROGRAM 'NOTEPAD.EXE'
    TYPE 'Hello, World! (3.1) "neo3x"'
    PRESS 'enter'
    TYPE 'second line: a+b=c'
    PRESS 'shift-home'          ; marks the line
    PRESS 'ctrl-insert'         ; copies it
    PRESS 'end'
    PRESS 'enter'
    PRESS 'shift-insert'        ; puts it in
    TAKE_PICTURE 'notepad'
    PRESS 'alt-f a'
    MOVE_ACTIVE 80, 60
    PRESS 'end'                 ; nothing is marked where the caret stands
    TAKE_PICTURE 'saveas'       ; whose Esc closes the dialog
    SAVE_AS 'c:\test.txt'
    TAKE_PICTURE 'saved'
    PRESS 'alt-f4'

    PROGRAM 'WRITE.EXE'
    TYPE 'A title'
    PRESS 'enter'
    TYPE 'Some words, '
    PRESS 'ctrl-b'
    TYPE 'bold'
    PRESS 'ctrl-b'
    TYPE ' and '
    PRESS 'ctrl-i'
    TYPE 'slanted'
    TAKE_PICTURE 'write'
    SAVE_AS 'c:\test.wri'
    PRESS 'alt-f4'
    VISIT 'WRITE.EXE C:\TEST.WRI', 'reopened'

    PROGRAM 'CARDFILE.EXE'
    PRESS 'f6'                  ; the first card's index line
    TYPE 'First card'
    PRESS 'enter'
    TYPE 'its text'
    PRESS 'f7'                  ; a new card
    TYPE 'Another'
    PRESS 'enter'
    TYPE '555-1234'
    TAKE_PICTURE 'cardfile'
    SAVE_AS 'c:\test.crd'
    PRESS 'alt-f4'

    SET_CLOCK 10, 11, 5         ; Calendar shows today
    PROGRAM 'CALENDAR.EXE'
    TYPE 'Lunch with Ann'
    TAKE_PICTURE 'calendar'
    SAVE_AS 'c:\test.cal'
    PRESS 'f9'                  ; the month
    TAKE_PICTURE 'month'
    PRESS 'alt-f4'
    VISIT 'CALENDAR.EXE C:\TEST.CAL', 'again'

    LOG_FILE 'C:\TEST.TXT'
    LOG_FILE 'C:\TEST.WRI', 6 * 32
    LOG_FILE 'C:\TEST.CRD'
    LOG_FILE 'C:\TEST.CAL', 2 * 32 + 12
    END_SESSION
MODULE_END
