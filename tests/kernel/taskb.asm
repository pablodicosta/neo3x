; SPDX-License-Identifier: GPL-2.0-or-later
; The second task of TASKS: the first letter of its command line says what to do.
%define MODULE 'TASKB'
%define STACK_SIZE 0x1200
%define HEAP_SIZE 0x300
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE LIBONE, 'LIBONE'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"

start:
    mov [ax_], ax
    mov [bx_], bx
    mov [cx_], cx
    mov [dx_], dx
    mov [si_], si
    mov [di_], di
    mov [sp_], sp
    mov [es_], es
    note "B starts"
    mov ax, [ax_]
    mov cx, [cx_]
    kernel InitTask
    mov [tail], bx
    mov [show], dx
    note "B after InitTask"
    kernel GetCurrentTask
    mov [task], ax
    mov es, [es_]
    mov bx, [tail]
    mov al, [es:bx]
    cmp al, 'r'
    je report
    cmp al, 'y'
    je yield
    cmp al, 'e'
    je events
    cmp al, 'w'
    je wait_for_event
    cmp al, 's'
    je signal
    cmp al, 'f'
    je fault
    note "B: no such command"
    jmp done

report:
    log "AX", word [ax_]
    log "BX", word [bx_]
    log "CX", word [cx_]
    log "DX", word [dx_]
    log "SI", word [si_]        ; no previous instance
    mov ax, ds
    sub ax, [di_]
    log "DS less DI", ax
    log "SP", word [sp_]
    logs "command line", es, [tail]
    log "how to show", word [show]
    logm "PSP 5Ch", es, 0x5c, 4
    logm "PSP 80h", es, 0x80, 10
    log "PSP 32h", word [es:0x32]
    mov ax, [es:0x2c]
    mov es, ax
    logs "environment", es, 0
    push es
    kernel GetSelectorLimit, es
    pop es
    logd "environment limit", dx, ax
    kernel WaitEvent, 0
    log "WaitEvent", ax
    kernel GetNumTasks
    log "GetNumTasks", ax
    mov es, [task]
    mov ax, [es:0x22]
    kernel IsTask, ax
    test ax, ax
    setnz al
    mov ah, 0
    log "parent is a task", ax
    mov ah, 0x47
    mov dl, 0
    mov si, buffer
    int 0x21
    logs "directory", ds, word buffer
    mov dx, root
    mov ah, 0x3b
    int 0x21
    CALL_IMPORT LIBONE, 2
    log "COUNT", ax
    jmp done

yield:
    kernel WaitEvent, 0
    note "B1"
    kernel Yield
    note "B2"
    kernel OldYield
    log "B3, OldYield", ax
    kernel Yield
    log "B4, Yield", ax
    jmp done

events:
    kernel WaitEvent, 0
    note "B posts"
    mov es, [task]
    kernel PostEvent, [es:0x22]
    note "B waits"
    kernel WaitEvent, 0
    note "B got one"
    mov es, [task]
    kernel PostEvent, [es:0x22]
    jmp done

wait_for_event:
    kernel WaitEvent, 0
    mov ax, [si_]
    test ax, ax
    setnz al
    mov ah, 0
    log "B has a previous instance", ax
    cmp word [si_], 0
    je .first
    mov ax, 0x5555
    kernel GetInstanceData, [si_], word shared, 2
    log "GetInstanceData", ax
    log " shared", word [shared]
    kernel GetModuleHandle, 0, [di_]
    kernel GetModuleUsage, ax
    log " usage", ax
    CALL_IMPORT LIBONE, 7
    log " LIBONE started", ax
.first:
    mov word [shared], 0x7777
    kernel WaitEvent, 0
    log "B woke, WaitEvent", ax
    jmp done

signal:
    kernel WaitEvent, 0
    MOV_SEGMENT ax, 1
    kernel SetTaskSignalProc, 0, ax, word signalled
    logd "SetTaskSignalProc", dx, ax
    kernel GlobalAlloc, 2, dword 1000
    mov ax, 0x4c07
    int 0x21

fault:
    kernel WaitEvent, 0
    kernel SetErrorMode, 2      ; no message
    log "error mode at the start", ax
    MOV_SEGMENT ax, 1
    kernel SetTaskSignalProc, 0, ax, word signalled
    note "B faults"
    mov ax, 0x1111
    mov word [0xfff0], ax       ; beyond the end of the segment
    note "it goes on"

done:
    note "B ends"
    mov ax, 0x4c00
    int 0x21

signalled:                      ; pascal (task or module, code, exit value, instance, queue)
    push bp
    mov bp, sp
    pusha
    push ds
    log "signal, BX", bx
    log " code", word [bp + 12]
    log " exit value", word [bp + 10]
    mov ax, [bp + 14]
    MOV_SEGMENT bx, 2
    mov ds, bx
    sub ax, [task]
    log " task", ax
    mov ax, [bp + 8]
    sub ax, [di_]
    log " instance", ax
    log " queue", word [bp + 6]
    pop ds
    popa
    pop bp
    xor ax, ax
    retf 10

SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
ax_: dw 0
bx_: dw 0
cx_: dw 0
dx_: dw 0
si_: dw 0
di_: dw 0
sp_: dw 0
es_: dw 0
tail: dw 0
show: dw 0
task: dw 0
shared: dw 0
root: db 'C:\', 0
buffer: times 70 db 0
MODULE_END
