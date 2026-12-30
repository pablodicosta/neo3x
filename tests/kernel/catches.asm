; SPDX-License-Identifier: GPL-2.0-or-later
; TOOLHELP: a function that gets the faults of all programs (InterruptRegister),
; and TerminateApp. The function takes notes, which are logged afterwards. It
; goes on elsewhere, passes the fault on, or ends the program. The other program
; is a second instance of this one.
%define MODULE 'CATCHES'
%include "ne.inc"
%include "kernel.inc"
%include "toolhelp.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD | SHARED
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

RESUME equ 0                    ; what the function does
PASS_ON equ 1
TERMINATE equ 2

%macro TRY 1                    ; title; then the instruction, and %%after
    note %1
    mov word [calls], 0
    mov word [resume], %%after
    mov [stack], sp
    mov ax, 0x1111
    mov bx, 0x2222
    jmp %%do
%%shown:
    call show_calls
    jmp %%end
%%do:
    %define AFTER %%after
    %define SHOWN %%shown
    %define END %%end
%endmacro
%macro TRIED 0
AFTER:
    mov [after], ax
    jmp SHOWN
END:
%endmacro

start:
    mov [previous], si
    kernel InitTask
    mov al, [es:bx]
    mov [wanted], al
    kernel WaitEvent, 0
    kernel GetCurrentTask
    mov [own_task], ax
    mov byte [wanted + 1], 0
    cmp word [previous], 0
    jne second

    kernel SetErrorMode, 2      ; no boxes
    toolhelp InterruptRegister, 0, cs, word caught
    log "InterruptRegister", ax
    toolhelp InterruptRegister, 0, cs, word caught
    log "InterruptRegister again", ax

    TRY "beyond the segment"
.write:
    mov [0xfff0], bx
    TRIED
    mov ax, [place]
    sub ax, .write
    log " IP less that of the instruction", ax
    TRY "a selector that does not exist"
    push word 0xfff7
    pop es
    TRIED
    push word 0
    pop es
    TRY "a division by zero"
    xor dx, dx
    div dl
    TRIED
    TRY "INT 1"
    int 1
    TRIED
    TRY "INT 3"
    int3
    TRIED
    TRY "DebugBreak"
    kernel DebugBreak
    TRIED
    TRY "no instruction"
    ud2
    TRIED
    TRY "INT 60h"
    TRIED
    TRY "lstrlen of a bad pointer"
    kernel lstrlen, 0xfff7, 0
    TRIED

    mov word [does], PASS_ON
    mov word [calls], 0
    kernel WinExec, ds, word faulty, word 1
    call wait_for_end
    note "a fault of another program, passed on"
    call show_calls
    mov word [does], TERMINATE
    mov word [calls], 0
    kernel WinExec, ds, word faulty, word 1
    call wait_for_end
    note "the same, ended by TerminateApp"
    call show_calls

    kernel WinExec, ds, word waiting, word 1
    kernel Yield
    kernel GetNumTasks
    log "programs", ax
    SIZE task, TASKENTRY_SIZE
    toolhelp TaskFirst, ds, task
.each:
    mov ax, [task + 4]
    cmp ax, [own_task]
    jne .found
    toolhelp TaskNext, ds, task
    test ax, ax
    jnz .each
.found:
    mov word [calls], 0
    toolhelp TerminateApp, [task + 4], 1
    note "TerminateApp of a waiting program"
    call wait_for_end
    call show_calls
    kernel GetNumTasks
    log " programs", ax
    toolhelp InterruptUnRegister, 0
    log "InterruptUnRegister", ax
    toolhelp InterruptUnRegister, 0
    log "InterruptUnRegister again", ax
    note "end"
    mov ax, 0x4c00
    int 0x21

wait_for_end:
    kernel Yield
    kernel GetNumTasks
    cmp ax, 1
    ja wait_for_end
    ret

show_calls:
    log " calls", word [calls]
    cmp word [calls], 0
    je .none
    log " number", word [number]
    IS_ZERO " no handle", word [handle]
    log " AX", word [saved_ax]
    log " BX", word [saved_bx]
    SAME " CS is ours", word [place + 2], cs
    SAME " as our task", word [as_task], word [own_task]
    SAME " on our stack", word [on_stack], ss
    log " its flags", word [flags_seen]
    log " stack used", word [used]
    log " AX afterwards", word [after]
.none:
    ret

; On the stack: TOOLHELP's address, AX, the number, a handle, IP, CS, flags
caught:
    push bp
    mov bp, sp
    push ds
    push bx
    push ax
    push ax
    MOV_SEGMENT ax, 2
    mov ds, ax
    pop bx
    inc word [calls]
    mov ax, [bp + 6]
    mov [saved_ax], ax
    mov ax, [bp - 4]
    mov [saved_bx], ax
    mov ax, [bp + 8]
    mov [number], ax
    mov ax, [bp + 10]
    mov [handle], ax
    mov ax, [bp + 12]
    mov [place], ax
    mov ax, [bp + 14]
    mov [place + 2], ax
    mov ax, [bp + 16]
    and ax, 0x0fd5              ; carry and the like, not the ones of the system
    mov [flags_seen], ax
    mov [on_stack], ss
    mov ax, [stack]
    sub ax, bp
    sub ax, 16
    mov [used], ax
    push es
    push cx
    push dx
    kernel GetCurrentTask
    mov [as_task], ax
    pop dx
    pop cx
    pop es
    cmp word [does], PASS_ON
    je .pass_on
    cmp word [does], TERMINATE
    jne .resume
    toolhelp TerminateApp, 0, 1 ; without a box
.pass_on:
    pop ax
    pop bx
    pop ds
    pop bp
    retf
.resume:
    mov ax, [resume]
    mov [bp + 12], ax
    push cs
    pop word [bp + 14]
    pop ax
    pop bx
    pop ds
    pop bp
    add sp, 10                  ; TOOLHELP's address, AX, number, handle
    iret

second:
    kernel SetErrorMode, 2
    cmp byte [wanted], 'w'
    je .wait
    mov [0xfff0], bx
    note "not reached"
.wait:
    kernel Yield
    jmp .wait

SEGMENT_AGAIN 2
previous: dw 0
wanted: db 0, 0
own_task: dw 0
faulty: db 'CATCHES.EXE f', 0
waiting: db 'CATCHES.EXE w', 0
does: dw RESUME
calls: dw 0
number: dw 0
handle: dw 0
saved_ax: dw 0
saved_bx: dw 0
place: dd 0
flags_seen: dw 0
on_stack: dw 0
stack: dw 0
used: dw 0
as_task: dw 0
resume: dw 0
after: dw 0
task: times TASKENTRY_SIZE db 0
MODULE_END
