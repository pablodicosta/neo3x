; SPDX-License-Identifier: GPL-2.0-or-later
; TOOLHELP: modules and tasks, one by one and as lists, compared with what
; KERNEL says of them.
%define MODULE 'LOOKUPS'
%include "ne.inc"
%include "kernel.inc"
%include "toolhelp.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro SHOW_MODULE 0
    logs " name", ds, module + 4
    SAME " its handle", word [module + 0x0e], word [own_module]
    log " usage", word [module + 0x10]
    logs " path", ds, module + 0x12
%endmacro
start:
    mov [instance], di
    kernel InitTask
    mov [own_psp], es
    kernel WaitEvent, 0
    kernel GetModuleHandle, ds, word name
    mov [own_module], ax
    kernel GetCurrentTask
    mov [own_task], ax

    note "modules"
    SIZE module, MODULEENTRY_SIZE
    toolhelp ModuleFirst, ds, module
    log "ModuleFirst", ax
    logs " name", ds, module + 4
.each_module:                   ; each has to be what KERNEL knows under that name
    inc word [count]
    kernel GetModuleHandle, ds, word module + 4
    cmp ax, [module + 0x0e]
    je .same_handle
    inc word [wrong]
.same_handle:
    kernel GetModuleUsage, [module + 0x0e]
    cmp ax, [module + 0x10]
    je .same_usage
    inc word [wrong]
.same_usage:
    kernel GetModuleFileName, [module + 0x0e], ds, word text, word 80
    kernel lstrcmpK, ds, word text, ds, word module + 0x12
    test ax, ax
    jz .same_path
    inc word [wrong]
.same_path:
    mov ax, [module + 0x0e]
    cmp ax, [own_module]
    jne .not_ours
    inc word [found]
.not_ours:
    toolhelp ModuleNext, ds, module
    test ax, ax
    jnz .each_module
    log "ModuleNext at the end", ax
    log " ours was there", word [found]
    log " that KERNEL sees differently", word [wrong]
    SIZE module, MODULEENTRY_SIZE
    toolhelp ModuleFindName, ds, module, ds, word name
    SAME "ModuleFindName: its handle", ax, word [own_module]
    SHOW_MODULE
    SIZE module, MODULEENTRY_SIZE
    toolhelp ModuleFindName, ds, module, ds, word small_name
    log "ModuleFindName in small letters", ax
    SIZE module, MODULEENTRY_SIZE
    toolhelp ModuleFindHandle, ds, module, [own_module]
    SAME "ModuleFindHandle: its handle", ax, word [own_module]
    SHOW_MODULE
    SIZE module, MODULEENTRY_SIZE
    toolhelp ModuleFindHandle, ds, module, ds
    IS_ZERO "ModuleFindHandle of an instance fails", ax
    SIZE module, MODULEENTRY_SIZE
    toolhelp ModuleFindHandle, ds, module, 0x1234
    log "ModuleFindHandle of nothing", ax
    SIZE module, MODULEENTRY_SIZE - 1
    toolhelp ModuleFirst, ds, module
    log "ModuleFirst with another size", ax

    note "tasks"
    SIZE task, TASKENTRY_SIZE
    toolhelp TaskFirst, ds, task
    log "TaskFirst", ax
%macro SHOW_TASK 0
    SAME " the task", word [task + 4], word [own_task]
    SAME " the instance", word [task + 8], word [instance]
    SAME " the module", word [task + 0x0a], word [own_module]
    SAME " the stack's top", word [task + 0x10], word [0x0a]
    SAME " its bottom", word [task + 0x14], word [0x0e]
    log " events", word [task + 0x16]
    log " queue", word [task + 0x18]
    logs " name", ds, task + 0x1a
    SAME " the PSP", word [task + 0x24], word [own_psp]
    SAME " SS is the data segment", word [task + 0x0c], ds
    log " next", word [task + 0x26]
%endmacro
    SHOW_TASK
    toolhelp TaskNext, ds, task
    log "TaskNext", ax
    SIZE task, TASKENTRY_SIZE
    toolhelp TaskFindHandle, ds, task, [own_task]
    log "TaskFindHandle", ax
    SHOW_TASK
    SIZE task, TASKENTRY_SIZE
    toolhelp TaskFindHandle, ds, task, [own_module]
    log "TaskFindHandle of a module", ax
    SIZE task, TASKENTRY_SIZE
    toolhelp TaskFindHandle, ds, task, 0x1234
    log "TaskFindHandle of nothing", ax
    SIZE task, TASKENTRY_SIZE - 1
    toolhelp TaskFirst, ds, task
    log "TaskFirst with another size", ax

    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
own_module: dw 0
own_task: dw 0
own_psp: dw 0
instance: dw 0
count: dw 0
found: dw 0
wrong: dw 0
name: db 'LOOKUPS', 0
small_name: db 'lookups', 0
module: times MODULEENTRY_SIZE db 0
task: times TASKENTRY_SIZE db 0
text: times 81 db 0
MODULE_END
