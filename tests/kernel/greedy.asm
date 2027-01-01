; SPDX-License-Identifier: GPL-2.0-or-later
; A program that frees what is not its own: the tables of a library and of its own task.
; Only for neo3x; the original does it, and Windows goes down.
%define MODULE 'GREEDY'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%macro REFUSED 2                ; the function, where the handle is
    kernel %1, [%2]
    sub ax, [%2]
    log %str(%1), ax            ; 0: it gives the handle back, which is its error
%endmacro
start:
    kernel InitTask
    kernel WaitEvent, 0
    TEXT 'LIBONE.DLL'
    kernel LoadLibrary, ds, last_text
    mov [library], ax
    kernel GetModuleHandle, 0, [library]
    mov [module], ax
    REFUSED GlobalFree, module
    REFUSED FreeSelector, module
    REFUSED FreeResource, module
    kernel GetCurrentTask
    mov [task], ax
    REFUSED GlobalFree, task
    TEXT 'LIBONE.DLL'
    kernel LoadLibrary, ds, last_text
    sub ax, [library]
    log 'LoadLibrary again', ax
    kernel FreeLibrary, [library]
    kernel FreeLibrary, [library]
    note 'end'
    mov ax, 0x4c00
    int 0x21
SEGMENT_AGAIN 2
library: dw 0
module: dw 0
task: dw 0
MODULE_END
