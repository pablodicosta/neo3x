; SPDX-License-Identifier: GPL-2.0-or-later
; Functions for faults of the processor, set with INT 31h 0203h, as GDI sets
; one for divisions by zero. And the other use that Windows makes of INT 31h.
%define MODULE 'EXCEPTN'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro GET 1                    ; number: CX:DX the function
    mov ax, 0x0202
    mov bl, %1
    int 0x31
%endmacro
%macro SET 3                    ; number, segment and offset of the function
    mov dx, %3
    mov cx, %2
    mov ax, 0x0203
    mov bl, %1
    int 0x31
%endmacro
%macro CARRY 1                  ; title: logs whether the last call failed
    setc al
    mov ah, 0
    log %1, ax
%endmacro
%macro KNOWN 0                  ; registers to find again
    mov bx, 0x2222
    mov cx, 0x3333
    mov si, 0x5555
    mov di, 0x6666
    mov bp, 0x7777
%endmacro
%macro SHOW_FAULT 1             ; label of the instruction
    log " error code", word [error]
    mov ax, [place]
    sub ax, %1
    log " IP less that of the instruction", ax
    mov ax, [place + 2]
    mov bx, cs
    sub ax, bx
    log " CS less the program's", ax
    mov ax, [place + 6]
    sub ax, [stack]
    log " SP less the program's", ax
    mov ax, [place + 8]
    mov bx, ss
    sub ax, bx
    log " SS less the program's", ax
    log " BX", word [seen]
    log " CX", word [seen + 2]
    log " SI", word [seen + 4]
    log " DI", word [seen + 6]
    log " BP", word [seen + 8]
    log " DS less the program's", word [seen + 10]
%endmacro
%macro SHOW_AFTER 0             ; what the program finds when it goes on
    mov [after], bx
    mov [after + 2], bp
    mov ax, sp
    sub ax, [stack]
    mov [after + 4], ax
    log " goes on, BX", word [after]
    log "  BP", word [after + 2]
    log "  SP moved", word [after + 4]
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    mov [stack], sp

    GET 0
    mov [old], dx
    mov [old + 2], cx
    CARRY "get 0: failed"
    SET 0, cs, handler
    CARRY "set 0: failed"
    GET 0
    pushf
    sub dx, handler
    mov ax, cs
    sub cx, ax
    or dx, cx
    log "get 0 less what was set", dx
    popf
    GET 0x20
    CARRY "get 20h: failed"

    note "a division by zero"
    mov word [resume], .divided
    KNOWN
    xor ax, ax
    xor dx, dx
.divide:
    div dl
.divided:
    SHOW_AFTER
    SHOW_FAULT .divide

    note "an address beyond the segment"
    GET 13
    mov [old_13], dx
    mov [old_13 + 2], cx
    SET 13, cs, handler
    mov word [resume], .written
    KNOWN
.write:
    mov [0xfff0], bx
.written:
    SHOW_AFTER
    SHOW_FAULT .write

    note "a selector that does not exist"
    mov word [resume], .loaded
    mov ax, 0xfff7
    KNOWN
.load:
    mov es, ax
.loaded:
    SHOW_AFTER
    SHOW_FAULT .load
    SET 13, [old_13 + 2], [old_13]

    ; The function gives the fault on to the one before, which is KERNEL's:
    ; then the function for INT 0 gets it.
    note "given on to the one before"
    mov dx, interrupt_0
    push ds
    push cs
    pop ds
    mov ax, 0x2500
    int 0x21
    pop ds
    SET 0, cs, give_on
    mov word [resume], .again
    KNOWN
    xor ax, ax
    div al
.again:
    SHOW_AFTER
    log " functions called", word [count]

    SET 0, [old + 2], [old]
    ; Which DOS programs in memory want to know of Windows (INT 2Fh 160Bh in
    ; real mode), as USER asks at its start
    push ds
    pop es
    mov di, real_registers
    mov ax, 0x0300
    mov bx, 0x002f
    xor cx, cx
    int 0x31
    CARRY "DOS programs in memory: failed"
    log " first, offset", word [real_registers]
    log " segment", word [real_registers + 0x22]

    note "end"
    mov ax, 0x4c00
    int 0x21

; On the stack: the return address, the error code, IP, CS, flags, SP, SS
handler:
    push bp
    mov bp, sp
    push ds
    push ax
    MOV_SEGMENT ax, 2
    push ds
    mov ds, ax
    mov [seen], bx
    mov [seen + 2], cx
    mov [seen + 4], si
    mov [seen + 6], di
    pop ax
    push bx
    mov bx, ds
    sub ax, bx
    pop bx
    mov [seen + 10], ax
    mov ax, [bp]
    mov [seen + 8], ax
    mov ax, [bp + 6]
    mov [error], ax
    mov ax, [bp + 8]
    mov [place], ax
    mov ax, [bp + 10]
    mov [place + 2], ax
    mov ax, [bp + 12]
    mov [place + 4], ax
    mov ax, [bp + 14]
    mov [place + 6], ax
    mov ax, [bp + 16]
    mov [place + 8], ax
    mov ax, [resume]
    mov [bp + 8], ax
    pop ax
    pop ds
    pop bp
    retf

give_on:                        ; DS is the program's: it made the fault
    inc word [count]
    jmp far [old]

interrupt_0:                    ; IP, CS, flags
    push bp
    mov bp, sp
    push ax
    push ds
    MOV_SEGMENT ax, 2
    mov ds, ax
    add word [count], 0x10
    mov ax, [resume]
    mov [bp + 2], ax
    pop ds
    pop ax
    pop bp
    iret

SEGMENT_AGAIN 2
old: dd 0
old_13: dd 0
stack: dw 0
resume: dw 0
error: dw 0
count: dw 0
place: times 5 dw 0
seen: times 6 dw 0
after: times 3 dw 0
real_registers:                 ; for INT 31h 0300h: 50 bytes, EAX at 1Ch
    times 0x1c db 0
    dd 0x160b
    times 50 - 0x20 db 0
MODULE_END
