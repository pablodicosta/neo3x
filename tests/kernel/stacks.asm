; SPDX-License-Identifier: GPL-2.0-or-later
; TOOLHELP: who called whom, and where a waiting task goes on. The other task is
; a second instance of this program.
%define MODULE 'STACKS'
%include "ne.inc"
%include "kernel.inc"
%include "toolhelp.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro SHOW_FRAME 1             ; label that IP is compared with
    log " segment", word [entry + 0x10]
    log " flags", word [entry + 0x12]
    SAME " our module", word [entry + 0x0e], word [own_module]
    SAME " our task", word [entry + 4], word [own_task]
    SAME " our stack", word [entry + 6], ss
    mov ax, [entry + 0x0c]
    sub ax, %1
    log " IP less the place after the call", ax
    mov ax, [entry + 8]
    log " BP", ax
%endmacro
%macro FIND_OTHER 0             ; the task that is not ours, in [other]
    SIZE task, TASKENTRY_SIZE
    toolhelp TaskFirst, ds, task
%%each:
    mov ax, [task + 4]
    mov [other], ax
    cmp ax, [own_task]
    jne %%found
    toolhelp TaskNext, ds, task
    test ax, ax
    jnz %%each
    mov word [other], 0
%%found:
%endmacro

start:
    mov [previous], si
    kernel InitTask
    kernel WaitEvent, 0
    kernel GetModuleHandle, ds, word name
    mov [own_module], ax
    kernel GetCurrentTask
    mov [own_task], ax
    cmp word [previous], 0
    jne second

    note "calls"
    push word 0
    mov bp, sp
    call near_one
after_near_one:
    pop ax

    note "another task"
    kernel WinExec, ds, word program, word 1
    FIND_OTHER
    IS_ZERO " there is none", word [other]
    SIZE entry, STACKENTRY_SIZE - 1
    toolhelp StackTraceFirst, ds, entry, [other]
    log "StackTraceFirst with another size", ax
    SIZE entry, STACKENTRY_SIZE
    toolhelp StackTraceFirst, ds, entry, [other]
    log "StackTraceFirst", ax
    ; Its place is one in KERNEL on the original, and on neo3x where the program goes on.
    log " flags", word [entry + 0x12]
    SAME " that task", word [entry + 4], word [other]
    SAME " our stack", word [entry + 6], ss
    log " BP", word [entry + 8]
    toolhelp TaskGetCSIP, [other]
    mov [place], ax
    mov [place + 2], dx
    SAME "TaskGetCSIP: the same CS", dx, word [entry + 0x0a]
    SAME " the same IP", ax, word [entry + 0x0c]
    SIZE entry, STACKENTRY_SIZE
    toolhelp StackTraceFirst, ds, entry, [own_task]
    log "StackTraceFirst of the running task", ax
    toolhelp TaskGetCSIP, [own_task]
    logd "TaskGetCSIP of the running task", dx, ax
    toolhelp TaskSetCSIP, [other], cs, word elsewhere
    mov [old_place], ax
    mov [old_place + 2], dx
    SAME "TaskSetCSIP: the old CS", word [old_place + 2], word [place + 2]
    SAME " the old IP", word [old_place], word [place]
    toolhelp TaskGetCSIP, [other]
    sub ax, elsewhere
    log "TaskGetCSIP less the new IP", ax
    kernel Yield
    note "back in the first"
    toolhelp TaskSwitch, [other], cs, word elsewhere_again
    log "TaskSwitch", ax
.wait:
    kernel Yield
    kernel GetNumTasks
    cmp ax, 1
    ja .wait
    note "end"
    mov ax, 0x4c00
    int 0x21

near_one:
    push bp
    mov bp, sp
    CALL_SEGMENT 3, far_one
    pop bp
    ret
; Called from segment 3
    EXPORT 1, 'TRACE', trace
trace:
    push bp
    mov bp, sp
    SIZE entry, STACKENTRY_SIZE
    toolhelp StackTraceCSIPFirst, ds, entry, ss, cs, word here, bp
here:
    log "StackTraceCSIPFirst", ax
    SHOW_FRAME here
    toolhelp StackTraceNext, ds, entry
    log "StackTraceNext, a far call", ax
    SHOW_FRAME 0
    toolhelp StackTraceNext, ds, entry
    log "StackTraceNext, one with an odd BP", ax
    SHOW_FRAME 0
    toolhelp StackTraceNext, ds, entry
    log "StackTraceNext, a near call", ax
    SHOW_FRAME after_near_one
    toolhelp StackTraceNext, ds, entry
    log "StackTraceNext at the end", ax
    pop bp
    retf

second:
    note "the second instance"
    push word 0
    mov bp, sp
    kernel Yield
after_yield:
    note "not reached: the first moved this task elsewhere"
    jmp done
elsewhere:
    note "elsewhere"
    kernel Yield
    note "not reached either"
    jmp done
elsewhere_again:
    note "elsewhere again"
done:
    mov ax, 0x4c00
    int 0x21

SEGMENT_BEGIN 3, CODE | MOVEABLE | PRELOAD
far_one:                        ; as compilers for Windows do: an odd BP
    inc bp
    push bp
    mov bp, sp
    CALL_ENTRY 1
    pop bp
    dec bp
    retf

SEGMENT_AGAIN 2
previous: dw 0
own_module: dw 0
own_task: dw 0
other: dw 0
place: dd 0
old_place: dd 0
name: db 'STACKS', 0
program: db 'STACKS.EXE', 0
entry: times STACKENTRY_SIZE db 0
task: times TASKENTRY_SIZE db 0
MODULE_END
