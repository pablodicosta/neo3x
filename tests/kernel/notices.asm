; SPDX-License-Identifier: GPL-2.0-or-later
; TOOLHELP: what a program that asked for notifications is told, while a library
; and a second instance of this program come and go. The function takes notes,
; because it must not call Windows; they are logged afterwards.
%define MODULE 'NOTICES'
%include "ne.inc"
%include "kernel.inc"
%include "toolhelp.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

NOTE_SIZE equ 32                ; number, data, task, the first 16 bytes there, 8 of a name
MOST_NOTES equ 60
LOAD_SEGMENT equ 1
FREE_SEGMENT equ 2
START_LIBRARY equ 3
START_TASK equ 4
EXIT_TASK equ 5
DELETE_MODULE equ 6
OUTPUT_STRING equ 11
LOG_ERROR equ 12
LOG_PARAMETER equ 13
RIP equ 7                       ; "rest in peace"

%macro REGISTER 2               ; title, flags
    toolhelp NotifyRegister, 0, cs, word told, %2
    log %1, ax
%endmacro
%macro SHOW 1                   ; title: what happened since the last time
    note %1
    call show_notes
%endmacro

start:
    mov [previous], si
    kernel InitTask
    mov al, [es:bx]             ; the command line
    mov [wanted], al
    kernel WaitEvent, 0
    kernel GetCurrentTask
    mov [own_task], ax
    cmp word [previous], 0
    je .first
    cmp byte [wanted], 'f'
    je .fatal
    mov ax, 0x4c37
    int 0x21
.fatal:
    mov bp, 0x5432
    kernel FatalExit, 0x1234
.first:
    REGISTER "NotifyRegister", 0
    REGISTER "NotifyRegister again", 0
    SHOW "nothing yet"
    kernel LoadLibrary, ds, word library_name
    mov [library], ax
    kernel GetModuleHandle, ds, word library_name
    mov [library_module], ax
    SHOW "LoadLibrary"
    kernel LoadLibrary, ds, word library_name
    SHOW "LoadLibrary again"
    kernel GetProcAddress, [library], dword 5
    mov [function], ax
    mov [function + 2], dx
    SHOW "GetProcAddress"
    call far [function]
    SHOW "a function in a segment that was not needed yet"
    kernel FreeLibrary, [library]
    SHOW "FreeLibrary"
    kernel FreeLibrary, [library]
    SHOW "FreeLibrary, the last"
    kernel WinExec, ds, word program, word 1
    SHOW "WinExec"
.wait:
    kernel Yield
    kernel GetNumTasks
    cmp ax, 1
    ja .wait
    SHOW "until it ended"
    kernel WinExec, ds, word fatal_program, word 1
.wait_fatal:
    kernel Yield
    kernel GetNumTasks
    cmp ax, 1
    ja .wait_fatal
    SHOW "a program that calls FatalExit"
    kernel GlobalAlloc, 2, dword 100
    kernel GlobalFree, ax
    SHOW "GlobalFree"
    kernel OutputDebugString, ds, word text
    SHOW "OutputDebugString"
    kernel LogError, 0x1234, ds, word text
    SHOW "LogError"
    kernel LogParamError, 0x2345, cs, word start, dword 0x56789abc
    SHOW "LogParamError"
    toolhelp NotifyUnRegister, 0
    log "NotifyUnRegister", ax
    toolhelp NotifyUnRegister, 0
    log "NotifyUnRegister again", ax

    REGISTER "NotifyRegister, with the switches of tasks", 1
    kernel WinExec, ds, word program, word 1
.wait_again:
    kernel Yield
    kernel GetNumTasks
    cmp ax, 1
    ja .wait_again
    SHOW "a program came and went"
    toolhelp NotifyUnRegister, 0
    REGISTER "NotifyRegister, with errors", 2
    kernel OutputDebugString, ds, word text
    kernel LogError, 0x1234, ds, word text
    kernel LogParamError, 0x2345, cs, word start, dword 0x56789abc
    SHOW "OutputDebugString, LogError and LogParamError"
    toolhelp NotifyUnRegister, 0
    note "end"
    mov ax, 0x4c00
    int 0x21

; BOOL told(WORD number, DWORD data)
told:
    push bp
    mov bp, sp
    push ds
    push es
    pusha
    MOV_SEGMENT ax, 2
    mov ds, ax
    cmp word [notes], MOST_NOTES
    jae .full
    push ds
    pop es
    mov ax, [notes]
    mov bx, NOTE_SIZE
    mul bx
    add ax, first_note
    mov di, ax
    inc word [notes]
    cld
    mov ax, [bp + 10]           ; the number
    stosw
    mov ax, [bp + 6]
    stosw
    mov ax, [bp + 8]
    stosw
    push es
    kernel GetCurrentTask
    pop es
    stosw
    mov bx, [bp + 10]
    cmp bx, LOAD_SEGMENT
    je .pointer
    cmp bx, START_LIBRARY
    je .pointer
    cmp bx, RIP
    je .pointer
    cmp bx, OUTPUT_STRING
    jb .full
.pointer:
    push ds
    lds si, [bp + 6]
    mov cx, 8
    rep movsw
    pop ds
    cmp bx, LOAD_SEGMENT
    jne .full
    push ds
    lds si, [bp + 6]
    lds si, [si + 12]           ; the module's name
    mov cx, 4
    rep movsw
    pop ds
.full:
    popa
    pop es
    pop ds
    pop bp
    xor ax, ax                  ; the others shall hear of it too
    retf 6

show_notes:
    mov si, first_note
.each:
    cmp word [notes], 0
    jne .one
    ret
.one:
    dec word [notes]
    mov ax, [si]
    log " told", ax
    SAME "  as our task", word [si + 6], word [own_task]
    cmp ax, LOAD_SEGMENT
    jne .not_load
    log "  size", word [si + 8]
    IS_ZERO "  no selector", word [si + 12]
    log "  segment", word [si + 14]
    mov ax, [si + 16]
    and ax, 1
    log "  data", ax
    mov ax, [si]
    log "  instances", word [si + 18]
    lea di, [si + 24]
    logm "  its name", ds, di, 6
.not_load:
    cmp ax, FREE_SEGMENT
    jne .not_free
    IS_ZERO "  no selector", word [si + 2]
.not_free:
    cmp ax, START_LIBRARY
    jne .not_library
    log "  size", word [si + 8]
    SAME "  the library", word [si + 12], word [library_module]
    log "  IP", word [si + 16]
.not_library:
    cmp ax, RIP
    jne .not_rip
    log "  size", word [si + 8]
    log "  BP", word [si + 18]
    log "  code", word [si + 20]
.not_rip:
    cmp ax, START_TASK
    jne .not_task
    mov dx, [si + 2]
    sub dx, start
    log "  IP less that of the start", dx
.not_task:
    cmp ax, EXIT_TASK
    jne .not_exit
    log "  data", word [si + 2]
.not_exit:
    cmp ax, OUTPUT_STRING
    jne .not_string
    lea di, [si + 8]
    logm "  its beginning", ds, di, 6
.not_string:
    cmp ax, LOG_ERROR
    jne .not_error
    lea di, [si + 8]
    logm "  the size and the error", ds, di, 6
    SAME "  the pointer", word [si + 14], text
.not_error:
    cmp ax, LOG_PARAMETER
    jne .not_parameter
    lea di, [si + 8]
    logm "  the size and the error", ds, di, 6
    mov dx, [si + 14]
    sub dx, start
    log "  the function", dx
.not_parameter:
    add si, NOTE_SIZE
    jmp .each

SEGMENT_AGAIN 2
previous: dw 0
wanted: db 0, 0
own_task: dw 0
library: dw 0
library_module: dw 0
function: dd 0
library_name: db 'LIBONE.DLL', 0
program: db 'NOTICES.EXE', 0
fatal_program: db 'NOTICES.EXE f', 0
text: db 'a text', 13, 10, 0      ; the original writes it to the serial port as well
notes: dw 0
first_note: times NOTE_SIZE * MOST_NOTES db 0
MODULE_END
