; SPDX-License-Identifier: GPL-2.0-or-later
; Someone works with files and programs: File Manager makes a folder, copies,
; renames and deletes; Program Manager gets a group with a program in it, which
; must still be there when it starts again.
%define MODULE 'FOLDERS'
%include "session.inc"

; Fills in a dialog, takes its picture, whose Esc closes it, and does it again.
%macro DIALOG 3-*               ; a macro, the picture, what to type
    %define %%picture %2
    %define %%fill %1
    %rotate 2
    %if %0 == 3
    %%fill %1
    %elif %0 == 4
    %%fill %1, %2
    %else
    %%fill %1, %2, %3
    %endif
    MOVE_ACTIVE 40, 80
    TAKE_PICTURE %%picture
    %if %0 == 3
    %%fill %1
    %elif %0 == 4
    %%fill %1, %2
    %else
    %%fill %1, %2, %3
    %endif
    MOVE_ACTIVE 40, 80
    PRESS 'enter'
%endmacro

%macro NEW_FOLDER 1
    PRESS 'alt-f e'
    TYPE %1
%endmacro
%macro FROM_TO 3                ; keys, from, to
    PRESS %1
    PRESS 'alt-f'
    TYPE %2
    PRESS 'tab'
    TYPE %3
%endmacro
%macro DELETE 1
    PRESS 'delete'
    TYPE %1
%endmacro
%macro NEW_GROUP 1
    PRESS 'alt-f n alt-g enter'
    TYPE %1
%endmacro
%macro NEW_ITEM 2
    PRESS 'alt-f n alt-i enter'
    TYPE %1
    PRESS 'tab'
    TYPE %2
%endmacro

    START_SESSION

    SET_CLOCK 10, 11, 5
    PROGRAM 'PROGMAN.EXE'
    PRESS 'alt-f r'
    TYPE 'winfile'
    PRESS 'enter'
    PAUSE 10
    MOVE_ACTIVE 0, 0
    DIALOG NEW_FOLDER, 'newdir', 'c:\newdir'
    DIALOG FROM_TO, 'copy', 'f8', 'c:\windows\c*.bmp', 'c:\newdir'
    PAUSE 20
    PRESS 'home'                ; goes there, in the tree
    TYPE 'n'
    PAUSE 5
    TAKE_PICTURE 'copied'
    PRESS 'alt-v o'             ; without the tree
    PRESS 'alt-v a'             ; all about each file
    TAKE_PICTURE 'details'
    DIALOG FROM_TO, 'rename', 'alt-f n', 'cars.bmp', 'trucks.bmp'
    PAUSE 5
    TAKE_PICTURE 'renamed'
    DIALOG DELETE, 'delete', 'castle.bmp'
    MOVE_ACTIVE 40, 80
    TAKE_PICTURE 'sure'
    DELETE 'castle.bmp'
    PRESS 'enter'
    PAUSE 5
    PRESS 'enter'
    PAUSE 5
    TAKE_PICTURE 'deleted'
    PRESS 'alt-f4'
    LOG_FILE 'C:\NEWDIR\TRUCKS.BMP', 32
    TAKE_PICTURE 'progman'
    PRESS 'alt-f n alt-g'       ; a new group
    MOVE_ACTIVE 40, 80
    TAKE_PICTURE 'new'
    DIALOG NEW_GROUP, 'group', 'Mine'
    DIALOG NEW_ITEM, 'item', 'My notes', 'notepad.exe'
    PAUSE 5
    TAKE_PICTURE 'made'
    PRESS 'alt-f4'
    PAUSE 5
    TAKE_PICTURE 'closed'
    PROGRAM 'PROGMAN.EXE'
    TAKE_PICTURE 'again'
    PRESS 'enter'               ; starts Notepad
    PAUSE 5
    MOVE_ACTIVE 0, 0
    TAKE_PICTURE 'notes'
    PRESS 'alt-f4'
    PRESS 'alt-f4'
    LOG_FILE 'C:\WINDOWS\PROGMAN.INI'
    END_SESSION
MODULE_END
