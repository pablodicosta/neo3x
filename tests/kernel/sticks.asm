; SPDX-License-Identifier: GPL-2.0-or-later
; The joystick through MMSYSTEM. The original has no driver for one on its disks:
; the answers are as Microsoft's description of such drivers says.
%define MODULE 'STICKS'
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
%include "sound.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "ask.inc"
%include "picture.inc"

%macro WHERE 2                  ; which one, title
    sound joyGetPos, %1, ds, word place
    log %2, ax
    logm "  x, y, z, buttons", ds, word place, 8
%endmacro

start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, [instance]
    START_CLOCK
    sound joyGetNumDevs
    log "devices", ax
    sound joyGetDevCaps, 0, ds, word capabilities, 54
    log "capabilities", ax
    logs " name", ds, word capabilities + 4
    logm " x, y, z from and to", ds, word capabilities + 36, 12
    logm " buttons, periods", ds, word capabilities + 48, 6
    WHERE 0, "none is connected"
    ASK '@joystick 0 0 0'
    AWAIT_ANSWERS next_message
    WHERE 0, "in the middle"
    ASK '@joystick -32767 16384 5'
    AWAIT_ANSWERS next_message
    WHERE 0, "left and half down, buttons 1 and 3"
    WHERE 1, "the second one"
    note "end"
    user ExitWindows, dword 0, 0

SEGMENT_AGAIN 2
instance: dw 0
capabilities: times 54 db 0
place: times 4 dw 0
MODULE_END
