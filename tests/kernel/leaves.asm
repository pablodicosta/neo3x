; SPDX-License-Identifier: GPL-2.0-or-later
; A program that lets others run while it ends, as MMSYSTEM does for one that has
; not closed its music. Another one ends meanwhile, and a third one stays.
%define MODULE 'LEAVES'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

KEPT equ 64                     ; bytes on the stack that have to stay

%macro LET_OTHERS_RUN 1
    mov cx, %1
%%next:
    push cx
    kernel Yield
    pop cx
    loop %%next
%endmacro

start:
    mov [own_stack], ss
    mov [own_top], sp
    mov al, [es:0x81]           ; the command line's first letter
    cmp al, ' '
    jne .read
    mov al, [es:0x82]
.read:
    mov [command], al
    kernel InitTask
    kernel WaitEvent, 0
    kernel GetCurrentTask
    mov [task], ax
    cmp byte [command], 'l'
    je leave
    cmp byte [command], 'd'
    je leave_deep
    cmp byte [command], 'f'
    je leave_with_fault

    TEXT 'TASKB y'
    kernel WinExec, ds, last_text, 1
    TEXT 'LEAVES l'
    kernel WinExec, ds, last_text, 1
    note "the one that stays"
    kernel GetNumTasks
    log "GetNumTasks", ax
    LET_OTHERS_RUN 20
    note "one that ends with much on its stack"
    TEXT 'LEAVES d'
    kernel WinExec, ds, last_text, 1
    LET_OTHERS_RUN 20
    note "one with a fault"
    TEXT 'LEAVES f'
    kernel WinExec, ds, last_text, 1
    LET_OTHERS_RUN 20
    note "it is alone, and the last one gets no signal"
    kernel GetNumTasks
    log "GetNumTasks", ax
    MOV_SEGMENT ax, 1
    kernel SetTaskSignalProc, 0, ax, word signalled
    mov ax, 0x4c00
    int 0x21

leave:
    MOV_SEGMENT ax, 1
    kernel SetTaskSignalProc, 0, ax, word signalled
    kernel GetNumTasks
    log "it leaves, GetNumTasks", ax
    mov ax, 0x4c00
    int 0x21

leave_deep:
    MOV_SEGMENT ax, 1
    kernel SetTaskSignalProc, 0, ax, word signalled
    sub sp, 0x400
    mov ax, 0x4c00
    int 0x21

leave_with_fault:
    MOV_SEGMENT ax, 1
    kernel SetTaskSignalProc, 0, ax, word signalled
    kernel SetErrorMode, 2      ; no message
    sub sp, 0x400
    mov [0xfff0], ax            ; beyond the end of the segment

signalled:                      ; pascal (task or module, code, exit value, instance, queue)
    push bp
    mov bp, sp
    pusha
    push ds
    kernel GetCurrentTask       ; each instance has its own data
    mov es, ax
    mov ds, [es:0x1c]
    log "a signal", word [bp + 12]
    kernel GetSelectorBase, ss
    mov si, ax
    mov di, dx
    kernel GetSelectorBase, [own_stack]
    sub ax, si
    sbb dx, di
    or ax, dx
    mov byte [on_own_stack], 0
    jnz .elsewhere
    inc byte [on_own_stack]
.elsewhere:
    log " on the program's stack", word [on_own_stack]
    cmp byte [on_own_stack], 0
    je .counted
    mov ax, [own_top]
    sub ax, sp
    mov al, 0
    log " bytes on it, without the last two digits", ax
.counted:
    kernel GetNumTasks
    log " GetNumTasks", ax
    kernel GetCurrentTask
    sub ax, [task]
    log " GetCurrentTask less the program's", ax
    kernel IsTask, [task]
    test ax, ax
    setnz al
    mov ah, 0
    log " IsTask", ax
    sub sp, KEPT
    mov si, sp
    xor bx, bx
.fill:
    mov [ss:si + bx], bl
    inc bx
    cmp bx, KEPT
    jb .fill
    LET_OTHERS_RUN 8
    note "it goes on"
    logm " the stack", ss, si, KEPT
    kernel GetNumTasks
    log " GetNumTasks", ax
    add sp, KEPT
    pop ds
    popa
    pop bp
    xor ax, ax
    retf 10

SEGMENT_AGAIN 2
own_stack: dw 0
own_top: dw 0
task: dw 0
on_own_stack: dw 0
command: db 0
MODULE_END
