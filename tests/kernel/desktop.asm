; SPDX-License-Identifier: GPL-2.0-or-later
; Starts Program Manager and programs that come with Windows, and asks for keys
; and for pictures of the screen, which has to have 640x480 pixels.
%define MODULE 'DESKTOP'
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "ask.inc"
%include "picture.inc"

; Starts a program and gives it time to draw.
%macro PROGRAM 1
    TEXT %1
    kernel WinExec, ds, last_text, 1
    cmp ax, 32
    jae %%started
    log %strcat(%1, ' does not start'), ax
%%started:
    call pause
%endmacro
%macro KEYS 1                   ; scan codes
    ASK %strcat('@keys ', %1)
    call pause
%endmacro
; A program, what it looks like, and its end.
%macro VISIT 2
    PROGRAM %1
    TAKE_PICTURE %2
    KEYS '38 3E BE B8'          ; Alt+F4
%endmacro

start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, [instance]
    START_CLOCK

    PROGRAM 'PROGMAN.EXE'
    TAKE_PICTURE 'progman'
    KEYS '38 21 A1 B8'          ; Alt+F
    TAKE_PICTURE 'menu'
    KEYS '01 81'                ; the picture's Esc closed the menu, this one leaves the bar
    KEYS '38 11 91 B8'          ; Alt+W, 2: the second group
    KEYS '03 83'
    KEYS '38 11 91 B8'          ; Alt+W, T: beside each other
    KEYS '14 94'
    TAKE_PICTURE 'groups'
    VISIT 'CALC.EXE', 'calc'
    VISIT 'CONTROL.EXE', 'control'
    VISIT 'CHARMAP.EXE', 'charmap'
    PROGRAM 'WINMINE.EXE'       ; the last one: Esc makes it an icon
    TAKE_PICTURE 'winmine'
    KEYS '38 3E BE B8'          ; so this ends Program Manager
    note "end"
    mov ax, 0x4c00
    int 0x21

pause:                          ; for 1.5 seconds
    mov si, 15
.next:
    push si
    call next_message
    pop si
    dec si
    jnz .next
    ret

SEGMENT_AGAIN 2
instance: dw 0
MODULE_END
