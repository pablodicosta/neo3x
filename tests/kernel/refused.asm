; SPDX-License-Identifier: GPL-2.0-or-later
; Gives functions of USER and GDI bad arguments. Only for neo3x, which says so on
; its standard error output.
%define MODULE 'REFUSED'
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, [instance]
    CALL_WITH USER, 111, 0x1234, 0x10, 0, dword 0   ; SendMessage
    CALL_WITH USER, 42, 0x4321, 1                   ; ShowWindow
    CALL_WITH USER, 57, dword 0                     ; RegisterClass
    CALL_WITH GDI, 45, 0x1111, 0x2222               ; SelectObject
    CALL_WITH GDI, 69, 0x2223                       ; DeleteObject
    CALL_WITH USER, 173, 0, dword 0x7777            ; LoadCursor
    CALL_WITH USER, 36, 0x5555, dword 0, 5          ; GetWindowText
    mov ax, 0x4c00
    int 0x21
SEGMENT_AGAIN 2
instance: dw 0
MODULE_END
