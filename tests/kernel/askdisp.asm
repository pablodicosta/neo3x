; SPDX-License-Identifier: GPL-2.0-or-later
; Looks for resources of the display driver, which neo3x takes from the file
; named in SYSTEM.INI (in the test: RESOURCE.EXE), and calls the driver.
; Only for neo3x: the original's driver is the file itself.
%define MODULE 'ASKDISP'
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE DISPLAY, 'DISPLAY'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro SHOW_RESOURCE 3          ; name, type, bytes to show
    TEXT %1
    mov si, last_text
    TEXT %2
    kernel FindResource, [display], ds, si, ds, last_text
    test ax, ax
    jnz %%found
    note %strcat(%1, ' ', %2, ' is not there')
    jmp %%done
%%found:
    mov si, ax
    kernel SizeofResource, [display], si
    log %strcat(%1, ' ', %2, ': length'), ax
    kernel LoadResource, [display], si
    kernel LockResource, ax
    mov es, dx
    mov di, ax
    logm " begins with", es, di, %3
%%done:
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    TEXT 'DISPLAY'
    kernel GetModuleHandle, ds, last_text
    mov [display], ax
    SHOW_RESOURCE '#1', '#10', 8
    SHOW_RESOURCE 'SECOND', '#10', 8
    SHOW_RESOURCE '#7', '#10', 5
    SHOW_RESOURCE '#1', 'MYTYPE', 8
    push ds
    push word information
    CALL_IMPORT DISPLAY, 101    ; Inquire
    note "the driver answers"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
display: dw 0
information: times 16 db 0
MODULE_END
