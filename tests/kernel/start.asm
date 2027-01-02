; SPDX-License-Identifier: GPL-2.0-or-later
; What a program finds when it starts: registers, InitTask, its data segment,
; PSP, environment, and what KERNEL says about it and about itself.
%define MODULE 'START'
%define HEAP_SIZE 0x800
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"

start:
    mov [saved], ax
    mov [saved + 2], bx
    mov [saved + 4], cx
    mov [saved + 6], dx
    mov [saved + 8], si
    mov [saved + 10], di
    mov [saved + 12], bp
    mov [saved + 14], sp
    mov [saved + 16], es
    log "AX", word [saved]
    log "BX", word [saved + 2]
    log "CX", word [saved + 4]
    log "DX", word [saved + 6]
    log "SI", word [saved + 8]
    log "BP", word [saved + 12]
    log "SP", word [saved + 14]
    mov ax, ds
    sub ax, [saved + 10]
    log "DS less DI", ax
    mov ax, ds
    mov bx, ss
    sub ax, bx
    log "DS less SS", ax
    logm "ES:0", es, 0, 2
    logm "start of the data segment", ds, 0, 16

    mov ax, [saved]             ; InitTask takes all these registers
    mov bx, [saved + 2]
    mov es, [saved + 16]
    kernel InitTask
    mov [saved], ax
    mov [saved + 2], bx
    mov [saved + 4], cx
    mov [saved + 6], dx
    mov [saved + 8], si
    mov [saved + 18], es
    mov ax, sp
    sub ax, [saved + 14]
    log "InitTask SP", ax
    mov ax, bp
    sub ax, sp
    log "InitTask BP less SP", ax
    pop ax
    log "InitTask leaves", ax
    push ax
    mov ax, [saved]
    sub ax, [saved + 16]
    log "InitTask AX less PSP", ax
    log "InitTask BX", word [saved + 2]
    mov ax, [saved + 14]
    sub ax, [saved + 4]
    log "SP less InitTask CX", ax
    log "InitTask DX", word [saved + 6]
    log "InitTask SI", word [saved + 8]
    mov ax, [saved + 18]
    sub ax, [saved + 16]
    log "InitTask ES less PSP", ax
    mov bx, [saved + 2]
    logs "command line", es, bx
    logm "PSP 80h", es, 0x80, 8
    logm "words 0 to 5", ds, 0, 6
    log "word 8", word [8]
    mov ax, [saved + 14]
    sub ax, [10]
    log "SP less word 0Ah", ax
    mov ax, [saved + 14]
    sub ax, [12]
    log "SP less word 0Ch", ax
    mov ax, [saved + 14]
    sub ax, [14]
    log "SP less word 0Eh", ax
    kernel WaitEvent, 0
    log "WaitEvent", ax

    ; The PSP and the environment
    mov es, [saved + 16]
    logm "PSP 0", es, 0, 2
    log "PSP 32h handles", word [es:0x32]
    logm "PSP 5Ch", es, 0x5c, 4
    logm "PSP 6Ch", es, 0x6c, 4
    kernel GetDOSEnvironment
    mov es, [saved + 16]
    log "environment offset", ax
    sub dx, [es:0x2c]
    log "environment less PSP 2Ch", dx
    mov ax, [es:0x2c]
    push es
    mov es, ax
    xor di, di
.variable:                      ; windir= is the one KERNEL adds
    cmp byte [es:di], 0
    je .path
    cmp dword [es:di], 'wind'
    jne .skip
    logs "environment", es, di
    push es
    kernel GetSelectorLimit, es ; programs read more than it has: a setup program 512 bytes from each variable on
    pop es
    logd "environment limit", dx, ax
.skip:
    xor al, al
    mov cx, 0xffff
    cld
    repne scasb
    jmp .variable
.path:
    log "strings after it", word [es:di + 1]
    add di, 3
    logs "program path", es, di
    pop es

    ; Versions and constants
    kernel GetVersion
    log "GetVersion", ax
    kernel GetWinFlags
    log "GetWinFlags", ax
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_WINFLAGS
    log "__WINFLAGS", ax
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_AHINCR
    log "__AHINCR", ax
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_AHSHIFT
    log "__AHSHIFT", ax
%macro FIXED 1
    MOV_IMPORT si, KERNEL, KERNEL_CONST_%1
    kernel GetSelectorBase, si
    logd %str(__%1 base), dx, ax
    kernel GetSelectorLimit, si
    logd %str(__%1 limit), dx, ax
    kernel SelectorAccessRights, si, 0, 0
    log %str(__%1 rights), ax
%endmacro
    FIXED 0040H
    FIXED A000H
    FIXED B800H
    FIXED F000H
    kernel GetExeVersion
    log "GetExeVersion", ax
    kernel GetExpWinVer, ds
    log "GetExpWinVer", ax
    mov ax, ds
    lar ax, ax
    log "LAR of DS", ax
    mov ax, cs
    lar ax, ax
    log "LAR of CS", ax

    ; Modules
    kernel GetModuleHandle, ds, word name_self
    mov si, ax
    mov es, ax
    logm "module", es, 0, 2
    log "its expected version", word [es:0x3e]
    log "its flags", word [es:0x0c]
    log "its heap", word [es:0x10]
    log "its stack", word [es:0x12]
    log "its segments", word [es:0x1c]
    and ax, 7
    log "module handle & 7", ax
    kernel GetModuleHandle, 0, ds
    sub ax, si
    log "by the data segment", ax
    kernel GetModuleHandle, 0, [saved + 10]
    sub ax, si
    log "by the instance", ax
    kernel GetModuleHandle, 0, cs
    sub ax, si
    log "by a code segment", ax
    kernel GetModuleHandle, ds, word name_file
    sub ax, si
    log "by the file name", ax
    kernel GetModuleHandle, ds, word name_none
    log "no such module", ax
    kernel GetExePtr, ds
    sub ax, si
    log "GetExePtr of the data segment", ax
    kernel GetModuleUsage, si
    log "usage", ax
    kernel GetModuleFileName, si, ds, word buffer, 100
    log "GetModuleFileName", ax
    logs "file", ds, word buffer
    kernel GetModuleFileName, si, ds, word buffer, 8
    log "with room for 8", ax
    logs "file", ds, word buffer
    kernel GetModuleHandle, ds, word name_kernel
    kernel GetModuleFileName, ax, ds, word buffer, 100
    logs "KERNEL's file", ds, word buffer
    kernel GetWindowsDirectory, ds, word buffer, 100
    log "GetWindowsDirectory", ax
    logs "directory", ds, word buffer
    kernel GetSystemDirectory, ds, word buffer, 100
    log "GetSystemDirectory", ax
    logs "directory", ds, word buffer
    kernel GetWindowsDirectory, ds, word buffer, 4
    log "with room for 4", ax

    ; The task
    kernel GetNumTasks
    log "GetNumTasks", ax
    kernel GetCurrentTask
    mov es, ax
    sub dx, ax
    log "first task less this one", dx
    log "events", word [es:6]
    log "priority", word [es:8]
    mov ax, [es:0x0c]
    mov bx, es
    sub ax, bx
    log "own handle", ax
    log "control word", word [es:0x14]
    log "flags", word [es:0x16]
    log "error mode", word [es:0x18]
    log "version", word [es:0x1a]
    mov ax, [es:0x1c]
    sub ax, [saved + 10]
    log "instance", ax
    mov ax, [es:0x1e]
    sub ax, si
    log "module", ax
    log "queue", word [es:0x20]
    mov ax, [es:0x60]
    sub ax, [saved + 16]
    log "PSP", ax
    log "transfer area", word [es:0x62]
    mov ax, [es:0x64]
    sub ax, [saved + 16]
    log "its segment", ax
    logm "drive and directory", es, 0x66, 10
    logm "name and mark", es, 0xf2, 10
    mov ah, 0x62
    int 0x21
    sub bx, [saved + 16]
    log "INT 21h 62h", bx
    kernel GetCurrentPDB
    sub ax, [saved + 16]
    log "GetCurrentPDB", ax
    kernel GetTaskDS
    sub ax, [saved + 10]
    log "GetTaskDS", ax
    kernel IsTask, es
    mov bx, es
    sub ax, bx
    log "IsTask", ax
    kernel IsTask, ds
    log "IsTask of the data segment", ax
    kernel GetTaskQueue, 0
    log "GetTaskQueue", ax
    kernel SetTaskQueue, 0, 0x1234
    log "SetTaskQueue", ax
    kernel SetTaskQueue, 0, 0
    log "again", ax
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
saved: times 10 dw 0
name_self: db 'start', 0
name_kernel: db 'KERNEL', 0
name_file: db 'C:\OTHER\START.EXE', 0
name_none: db 'NOTHERE', 0
buffer: times 100 db 0
MODULE_END
