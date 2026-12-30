; SPDX-License-Identifier: GPL-2.0-or-later
; Stands in for USER: writes down when KERNEL calls which of its functions.
%define MODULE 'USER'
%define LIBRARY
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE GDI, 'GDI'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"

; Logs a call, the program that runs, and the words of arguments, last one first.
%macro CALLED 2                 ; name, how many words of arguments
    push bp
    mov bp, sp
    pusha
    push ds
    push es
    note %strcat('USER ', %1)
    call log_task
    %assign %%at 6
    %rep %2
        log " argument", word [bp + %%at]
        %assign %%at %%at + 2
    %endrep
    pop es
    pop ds
    popa
    pop bp
%endmacro
; The arguments may be handles: those are not logged.
%macro CALLED_WITH 1-*          ; name, places of the words to log
    push bp
    mov bp, sp
    pusha
    push ds
    push es
    note %strcat('USER ', %1)
    call log_task
    %rep %0 - 1
        %rotate 1
        log " argument", word [bp + %1]
    %endrep
    pop es
    pop ds
    popa
    pop bp
%endmacro

start:
    note "USER starts"
    call log_modules
    mov ax, 1
    retf

    EXPORT 1, 'MESSAGEBOX', message_box
message_box:                    ; pascal (window, text, title, style)
    CALLED_WITH 'MessageBox', 6
    push bp
    mov bp, sp
    logs " text", word [bp + 14], word [bp + 12]
    pop bp
    mov ax, 1
    retf 12

    EXPORT 7, 'EXITWINDOWS', exit_windows
exit_windows:                   ; pascal (code, reserved)
    CALLED 'ExitWindows', 2
    kernel ExitKernel, 0

    EXPORT 8, 'WEP', wep
wep:
    note "USER ends"
    mov ax, 1
    retf 2

    EXPORT 284, 'GETFREESYSTEMRESOURCES', get_free_system_resources
get_free_system_resources:      ; pascal (which)
    CALLED 'GetFreeSystemResources', 1
    push ds
    MOV_SEGMENT ax, 2
    mov ds, ax
    mov ax, [free]
    pop ds
    retf 2

    EXPORT 314, 'SIGNALPROC', signal_proc
signal_proc:                    ; pascal (task or module, code, exit value, instance, queue)
    CALLED_WITH 'SignalProc', 12, 10
    push bp
    mov bp, sp
    call log_module
    test byte [bp + 12], 0xc0   ; a library, which is 1 in use when it goes
    jz .task
    kernel GetModuleUsage, word [bp + 14]
    log " in use", ax
.task:
    pop bp
    xor ax, ax
    retf 10

    EXPORT 320, 'SYSERRORBOX', sys_error_box
sys_error_box:                  ; pascal (text, title, three buttons)
    CALLED 'SysErrorBox', 3
    push bp
    mov bp, sp
    logs " text", word [bp + 18], word [bp + 16]
    logs " title", word [bp + 14], word [bp + 12]
    push ds
    MOV_SEGMENT ax, 2
    mov ds, ax
    mov ax, [button]
    pop ds
    test ax, ax                 ; as USER answers when it shows no box
    jz .chosen
    cmp word [bp + 6], 0        ; the button on the right
    jne .chosen
    mov ax, 2                   ; a single one is in the middle
.chosen:
    pop bp
    retf 14

    EXPORT 332, 'USERYIELD', user_yield
user_yield:
    CALLED 'UserYield', 0
    retf

    EXPORT 333, 'ISUSERIDLE', is_user_idle
is_user_idle:                   ; called again and again: counts
    push ds
    MOV_SEGMENT ax, 2
    mov ds, ax
    inc word [idle]
    pop ds
    mov ax, 1
    retf

    EXPORT 334, 'IDLECALLS', idle_calls
idle_calls:                     ; for BOOT: how often, since the last question
    push ds
    MOV_SEGMENT ax, 2
    mov ds, ax
    xor ax, ax
    xchg ax, [idle]
    pop ds
    retf

    EXPORT 335, 'SETFREE', set_free
set_free:                       ; for BOOT: pascal (what GetFreeSystemResources answers)
    push bp
    mov bp, sp
    push ds
    MOV_SEGMENT ax, 2
    mov ds, ax
    mov ax, [bp + 6]
    mov [free], ax
    pop ds
    pop bp
    retf 2

    EXPORT 336, 'SETBUTTON', set_button
set_button:                     ; for BOXES: pascal (what SysErrorBox answers when there is a choice)
    push bp
    mov bp, sp
    push ds
    MOV_SEGMENT ax, 2
    mov ds, ax
    mov ax, [bp + 6]
    mov [button], ax
    pop ds
    pop bp
    retf 2

    EXPORT 400, 'FINALUSERINIT', final_user_init
final_user_init:
    CALLED 'FinalUserInit', 0
    call log_modules
    retf

log_task:                       ; the running program, from its task database
    kernel GetCurrentTask
    test ax, ax
    jz .none
    mov es, ax
    logs " while in", es, 0xf2
    ret
.none:
    note " while in no program"
    ret

log_module:                     ; signals 40h and 80h: the name of the module at [BP + 14]
    cmp word [bp + 12], 0x40
    je .module
    cmp word [bp + 12], 0x80
    jne .done
.module:
    mov es, [bp + 14]
    call log_name
.done:
    ret

log_name:                       ; ES: a module, whose table begins as in its file
    mov bx, [es:0x26]
    inc bx
    logs " module", es, bx      ; the word 0 follows it
    ret

log_modules:                    ; all, in the order in which they were loaded
    kernel GetModuleHandle, cs, word .kernel
    mov es, ax
.next:
    call log_name
    mov ax, [es:6]
    test ax, ax
    jz .end
    mov es, ax
    jmp .next
.end:
    ret
.kernel: db 'KERNEL', 0

SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
idle: dw 0
free: dw 90                     ; percent
button: dw 1
MODULE_END
