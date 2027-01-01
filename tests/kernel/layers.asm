; SPDX-License-Identifier: GPL-2.0-or-later
; In which order libraries that use each other go: with FreeLibrary, in two ways, and when
; the program ends that uses all of them.
%define MODULE 'LAYERS'
%include "ne.inc"
%include "kernel.inc"
%include "toolhelp.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%macro LOAD 2                   ; file, where its handle goes
    TEXT %1
    kernel LoadLibrary, ds, last_text
    mov [%2], ax
    cmp ax, 32
    setae al
    mov ah, 0
    log %strcat('LoadLibrary ', %1), ax
%endmacro
%macro FREE 2                   ; title, where its handle is; then those that went, in their order
    note %strcat('FreeLibrary of ', %1)
    kernel FreeLibrary, [%2]
    call show_gone
%endmacro
start:
    kernel InitTask
    kernel WaitEvent, 0
    toolhelp NotifyRegister, 0, cs, word told, 0
    LOAD 'LIBTOP.DLL', top
    FREE 'LIBTOP', top
    LOAD 'LIBBASE.DLL', base
    LOAD 'LIBTOP.DLL', top
    FREE 'LIBBASE, which others use', base
    FREE 'LIBTOP', top
    LOAD 'LIBMID.DLL', middle
    LOAD 'LIBTOP.DLL', top
    FREE 'LIBTOP', top
    FREE 'LIBMID', middle
    LOAD 'LIBSICK.DLL', base
    FREE 'LIBSICK', base
    note 'a program that uses them'
    TEXT 'USER1.EXE'
    kernel WinExec, ds, last_text, 1
    call wait_for_it
    TEXT 'USER2.EXE'
    kernel WinExec, ds, last_text, 1
    call wait_for_it
    note 'end'
    mov ax, 0x4c00
    int 0x21
wait_for_it:
    kernel Yield
    kernel GetNumTasks
    cmp ax, 1
    ja wait_for_it
show_gone:
    pusha
    mov si, gone
    mov cx, [gone_count]
    jcxz .none
.each:
    logs '  removed', ds, si
    add si, 16
    loop .each
.none:
    mov word [gone_count], 0
    popa
    ret

told:                           ; pascal (number, data): takes notes, for it must not call Windows
    push bp
    mov bp, sp
    push ds
    push es
    pusha
    cmp word [bp + 10], 6       ; a module goes; the data is its handle
    jne .leave
    MOV_SEGMENT ax, 2
    mov ds, ax
    mov ax, [bp + 6]
    or ax, 1
    mov es, ax
    mov bx, [gone_count]
    inc word [gone_count]
    shl bx, 4
    mov si, [es:0x26]           ; the resident names: the first is its own
    mov cl, [es:si]
    mov ch, 0
.copy:
    inc si
    mov al, [es:si]
    mov [gone + bx], al
    inc bx
    loop .copy
    mov byte [gone + bx], 0
.leave:
    popa
    pop es
    pop ds
    pop bp
    xor ax, ax
    retf 6
SEGMENT_AGAIN 2
base: dw 0
middle: dw 0
top: dw 0
gone_count: dw 0
gone: times 16 * 12 db 0
MODULE_END
