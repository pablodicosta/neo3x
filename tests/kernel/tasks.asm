; SPDX-License-Identifier: GPL-2.0-or-later
; Two tasks: starting one, taking turns, events, priorities, the end.
%define MODULE 'TASKS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro RUN 2                    ; command line, how to show it
    TEXT %1
    kernel WinExec, ds, last_text, %2
    call log_started
%endmacro
%macro GONE 1
    TEXT %1
    kernel GetModuleHandle, ds, last_text
    test ax, ax
    setz al
    mov ah, 0
    log %strcat(%1, ' is gone'), ax
%endmacro

log_started:                    ; AX: an instance or an error
    mov [child], ax
    cmp ax, 32
    jb .error
    note "started"
    ret
.error:
    log "error", ax
    ret

start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    kernel GetCurrentTask
    mov [task], ax

    ; A task that reports what it finds
    RUN 'TASKB  report this', 3
    kernel GetNumTasks
    log "GetNumTasks", ax
    kernel Yield
    kernel GetNumTasks
    log "GetNumTasks", ax
    GONE 'TASKB'
    GONE 'LIBONE'
    mov ah, 0x47
    mov dl, 0
    mov si, buffer
    int 0x21
    logs "directory", ds, word buffer

    ; Turns
    RUN 'TASKB.EXE y', 1
    note "A1"
    kernel Yield
    log "A2, Yield", ax
    kernel OldYield
    log "A3, OldYield", ax
    kernel Yield
    note "A4"
    kernel Yield
    note "A5"
    kernel Yield
    GONE 'TASKB'

    ; Events
    RUN 'C:\WINDOWS\TASKB.EXE e', 1
    note "A waits"
    kernel WaitEvent, 0
    note "A got one"
    call other_task
    kernel PostEvent, [other]
    sub ax, [other]
    log "PostEvent less the task", ax
    kernel WaitEvent, 0
    note "A got another"
    kernel Yield
    GONE 'TASKB'

    ; Two instances
    RUN 'TASKB w1', 1
    kernel Yield
    RUN 'TASKB w2', 1
    kernel Yield
    kernel GetModuleHandle, 0, [child]
    kernel GetModuleUsage, ax
    log "usage of TASKB", ax
    kernel GetNumTasks
    log "GetNumTasks", ax
    call other_task
    kernel PostEvent, [other]
    kernel DirectedYield, [other]
    log "A, DirectedYield", ax
    kernel GetNumTasks
    log "GetNumTasks", ax
    call other_task
    kernel SetPriority, [other], -5
    log "SetPriority", ax
    kernel SetPriority, [other], 2
    log "SetPriority", ax
    call log_order
    kernel LockCurrentTask, 1
    test ax, ax
    setnz al
    mov ah, 0
    log "LockCurrentTask", ax
    kernel PostEvent, [other]
    kernel IsTaskLocked
    test ax, ax
    setnz al
    mov ah, 0
    log "IsTaskLocked", ax
    kernel Yield
    note "A yielded while locked"
    kernel LockCurrentTask, 0
    log "LockCurrentTask", ax
    kernel Yield
    note "A yielded"
    kernel Yield
    GONE 'TASKB'

    ; The signal at the end
    RUN 'TASKB s', 1
    kernel Yield
    kernel Yield
    GONE 'TASKB'

    ; LoadModule with a block of parameters
    mov word [parameters], 0
    mov word [parameters + 2], tail
    mov [parameters + 4], ds
    mov word [parameters + 6], show
    mov [parameters + 8], ds
    TEXT 'TASKB.EXE'
    kernel LoadModule, ds, last_text, ds, word parameters
    call log_started
    kernel Yield
    kernel GlobalAlloc, 2, dword 64
    mov [parameters], ax
    kernel GlobalLock, ax
    mov es, dx
    mov dword [es:0], 'OWN='
    mov dword [es:4], '1'
    mov dword [es:6], 0
    mov byte [tail + 1], 'r'
    TEXT 'TASKB.EXE'
    kernel LoadModule, ds, last_text, ds, word parameters
    call log_started
    kernel Yield

    ; What fails
    RUN 'NOTHERE', 1
    RUN 'C:\NOWHERE\NOTHERE.EXE', 1
    RUN '', 1
    TEXT 'TASKB.EXE'
    kernel LoadModule, ds, last_text, dword -1
    call log_started
    note "end"
    mov ax, 0x4c00
    int 0x21

other_task:                     ; [other]: the first task that is not this one
    mov ax, dx
    kernel GetCurrentTask
.next:
    cmp dx, [task]
    jne .found
    mov es, dx
    mov dx, [es:0]
    test dx, dx
    jnz .next
.found:
    mov [other], dx
    ret

log_order:                      ; the priorities, in the order of the list
    kernel GetCurrentTask
.next:
    test dx, dx
    jz .done
    mov es, dx
    log "a task's priority", word [es:8]
    log " events", word [es:6]
    mov dx, [es:0]
    jmp .next
.done:
    ret

SEGMENT_AGAIN 2
instance: dw 0
task: dw 0
other: dw 0
child: dw 0
parameters: dw 0, 0, 0, 0, 0, 0, 0
show: dw 2, 7
tail: db 2, ' q', 13
buffer: times 100 db 0
MODULE_END
