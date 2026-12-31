; SPDX-License-Identifier: GPL-2.0-or-later
; Whose is it? What GetExePtr answers for handles and selectors of all kinds, and
; the functions that take such a handle in place of a module.
%define MODULE 'OWNERS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro OWNER 2                  ; title, handle
    mov ax, %2
    mov [handle], ax
    note %1
    call owner
%endmacro
; What a function answers: 0 nobody, 1 this program, 2 the library, FFFFh something else
who:
    mov bx, 0
    test ax, ax
    jz .known
    inc bx
    cmp ax, [program]
    je .known
    inc bx
    cmp ax, [library]
    je .known
    mov bx, 0xffff
.known:
    ret
owner:
    kernel GetExePtr, [handle]
    call who
    log " GetExePtr", bx
    kernel GetModuleHandle, 0, [handle]
    call who
    log " GetModuleHandle", bx
    kernel GetModuleUsage, [handle]
    log " GetModuleUsage", ax
    kernel GetExpWinVer, [handle]
    log " GetExpWinVer", ax
    kernel GetModuleFileName, [handle], ds, word name, 80
    log " GetModuleFileName", ax
    ret

start:
    mov [instance], di
    mov [environment], es
    kernel InitTask
    mov [prefix], es
    kernel WaitEvent, 0
    TEXT 'OWNERS'
    kernel GetModuleHandle, ds, last_text
    mov [program], ax
    TEXT 'LIBTWO.DLL'
    kernel LoadLibrary, ds, last_text
    kernel GetExePtr, ax
    mov [library], ax

    OWNER "the module", [program]
    OWNER "the instance", [instance]
    OWNER "the code", cs
    OWNER "the stack", ss
    kernel GetCurrentTask
    mov [task], ax
    OWNER "the task", [task]
    OWNER "its program segment prefix", [prefix]
    mov es, [prefix]
    OWNER "its environment", [es:0x2c]
    mov es, [task]
    OWNER "its queue", [es:0x20]
    mov es, [task]
    OWNER "the code of its thunks", [es:0xb0]

    kernel GlobalAlloc, 0, dword 0x100
    mov [memory], ax
    OWNER "fixed memory", [memory]
    mov ax, [memory]
    or ax, 1
    mov [selector], ax
    OWNER "its selector", [selector]
    kernel PrestoChangoSelector, [selector], [selector]
    OWNER "as code", [selector]
    kernel GlobalAlloc, 2, dword 0x100
    mov [memory], ax
    OWNER "moveable memory", [memory]
    kernel GlobalAlloc, 0x2002, dword 0x100
    mov [memory], ax
    OWNER "shared memory", [memory]
    kernel GlobalAlloc, 0x0102, dword 0
    mov [memory], ax
    OWNER "memory without bytes", [memory]
    kernel GlobalFree, [memory]
    OWNER "memory that was freed", [memory]
    TEXT 'FIXED'
    kernel GetProcAddress, [library], ds, last_text
    mov [procedure], ax
    mov [procedure + 2], dx
    call far [procedure]
    mov [memory], ax
    OWNER "memory that the library allocates", [memory]

    kernel AllocSelector, ds
    mov [selector], ax
    OWNER "another selector for the data", [selector]
    kernel FreeSelector, [selector]
    kernel AllocDStoCSAlias, ds
    mov [selector], ax
    OWNER "the data as code", [selector]
    kernel FreeSelector, [selector]
    kernel MakeProcInstance, cs, word owner, [instance]
    mov [selector], dx
    OWNER "a thunk", [selector]
    OWNER "the library", [library]
    OWNER "nothing", 0
    OWNER "the memory of the BIOS", 0x40
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
handle: dw 0
instance: dw 0
environment: dw 0
prefix: dw 0
task: dw 0
program: dw 0
library: dw 0
memory: dw 0
selector: dw 0
procedure: dd 0
name: times 80 db 0
MODULE_END
