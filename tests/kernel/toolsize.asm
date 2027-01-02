; SPDX-License-Identifier: GPL-2.0-or-later
; The size that a program has to write into each structure before it calls TOOLHELP: what the
; functions do with a wrong one. Programs forget it.
%define MODULE 'TOOLSIZE'
%include "ne.inc"
%include "kernel.inc"
%include "toolhelp.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro SIZES 3+                 ; title, the right size, the function and its arguments: a digit for each size that it takes
    jmp %%begin
%%call:
    toolhelp %3
    ret
%%one:                          ; with the size in EAX; BX gets the answer as its lowest digit
    mov [structure], eax
    push bx
    call %%call
    pop bx
    shl bx, 4
    test ax, ax
    jz %%no
    inc bx
%%no:
    ret
%%begin:
    push ds
    pop es
    mov di, structure + 4
    mov cx, 200
    xor ax, ax
    rep stosw
    xor bx, bx
    mov eax, %2
    call %%one
    xor eax, eax
    call %%one
    mov eax, %2 - 2
    call %%one
    mov eax, %2 + 0x07da0000
    call %%one
    log %1, bx
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel GlobalAlloc, 2, dword 100
    mov [block], ax
    kernel GetCurrentTask
    mov [task], ax
    kernel GetModuleHandle, ds, word own_name
    mov [module], ax
    kernel LocalInit, 0, 0, 0x200

    note 'the right size, 0, 2 bytes less, one with a high word'
    SIZES 'GlobalInfo', GLOBALINFO_SIZE, GlobalInfo, ds, word structure
    SIZES 'GlobalFirst', GLOBALENTRY_SIZE, GlobalFirst, ds, word structure, 0
    SIZES 'GlobalEntryHandle', GLOBALENTRY_SIZE, GlobalEntryHandle, ds, word structure, [block]
    SIZES 'GlobalEntryModule', GLOBALENTRY_SIZE, GlobalEntryModule, ds, word structure, [module], 1
    SIZES 'LocalInfo', LOCALINFO_SIZE, LocalInfo, ds, word structure, ds
    SIZES 'LocalFirst', LOCALENTRY_SIZE, LocalFirst, ds, word structure, ds
    SIZES 'ModuleFirst', MODULEENTRY_SIZE, ModuleFirst, ds, word structure
    SIZES 'ModuleFindName', MODULEENTRY_SIZE, ModuleFindName, ds, word structure, ds, word own_name
    SIZES 'ModuleFindHandle', MODULEENTRY_SIZE, ModuleFindHandle, ds, word structure, [module]
    SIZES 'TaskFirst', TASKENTRY_SIZE, TaskFirst, ds, word structure
    SIZES 'TaskFindHandle', TASKENTRY_SIZE, TaskFindHandle, ds, word structure, [task]
    SIZES 'StackTraceCSIPFirst', STACKENTRY_SIZE, StackTraceCSIPFirst, ds, word structure, ss, cs, word start, bp
    SIZES 'MemManInfo', MEMMANINFO_SIZE, MemManInfo, ds, word structure
    SIZES 'TimerCount', TIMERINFO_SIZE, TimerCount, ds, word structure
    note 'MemManInfo without a size'
    mov dword [structure], 0
    toolhelp MemManInfo, ds, word structure
    log '  the size afterwards', word [structure]
    log '  size of a page', word [structure + 0x28]
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
own_name: db 'TOOLSIZE', 0
block: dw 0
task: dw 0
module: dw 0
structure: times 210 dw 0
MODULE_END
