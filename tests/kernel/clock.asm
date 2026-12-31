; SPDX-License-Identifier: GPL-2.0-or-later
; TIMER.DRV, which MMSYSTEM uses for its time: the answers to MMSYSTEM's
; messages, and timer events, whose functions it calls as an interrupt.
%define MODULE 'CLOCK'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro SEND 3                   ; message, two double words
    push dword 0
    push word 0
    push word %1
    push dword %2
    push dword %3
    call far [driver]
%endmacro
%macro SHOW 4                   ; title, message, two double words
    SEND %2, %3, %4
    logd %1, dx, ax
%endmacro
%macro TIME 0                   ; in EAX
    SEND 0x808, 0, 0
    push dx
    push ax
    pop eax
%endmacro

; SET delay, resolution, flags (0 once, 1 again and again): the event's number in AX
%macro SET 3
    mov word [event], %1
    mov word [event + 2], %2
    mov word [event + 12], %3
    SEND 0x804, [event_place], 0
%endmacro
; Ticks of the PC's clock, 55 ms each
%macro PASS 1
    mov cx, %1
    call pass
%endmacro
pass:
    push es
    push bx
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    mov bx, [es:0x6c]
.wait:
    mov ax, [es:0x6c]
    sub ax, bx
    cmp ax, cx
    jb .wait
    pop bx
    pop es
    ret

; pascal (number, message, two double words of the user, two of nothing)
called:
    push bp
    mov bp, sp
    push ds
    pusha
    MOV_SEGMENT ax, 2
    mov ds, ax
    inc word [calls]
    lea si, [bp + 6]
    mov di, 0
.next:
    mov ax, [ss:si]
    mov [arguments + di], ax
    add si, 2
    add di, 2
    cmp di, 16
    jb .next
    pushf
    pop word [its_flags]
    mov ax, [stop_after]        ; stops itself
    cmp ax, [calls]
    jne .done
    SEND 0x800, [number], 0
    mov [stopped], ax
.done:
    popa
    pop ds
    pop bp
    retf 16

; CX: at least so often, DX: at most
called_about:
    mov ax, [calls]
    cmp ax, cx
    jb .wrong
    cmp ax, dx
    ja .wrong
    note "  as often as it should be"
    ret
.wrong:
    log "  called", ax
    ret

events:
    mov ax, ds
    mov [event_place + 2], ax
    mov word [event_place], event
    mov word [event + 4], called
    MOV_SEGMENT ax, 1
    mov [event + 6], ax
    mov dword [event + 8], 0x12345678

    note "an event of 100 ms, once"
    SET 100, 0, 0
    mov [number], ax
    test ax, ax
    setnz al
    mov ah, 0
    log " it has a number", ax
    mov ax, [calls]
    log " called at once", ax
    PASS 6
    log " after 6 ticks called", word [calls]
    mov ax, [arguments + 14]
    sub ax, [number]
    log " its number less that", ax
    log " message", word [arguments + 12]
    logd " the user's", word [arguments + 10], word [arguments + 8]
    logm " two more", ds, word arguments, 8
    mov ax, [its_flags]
    shr ax, 9
    and ax, 1
    log " interrupts on", ax
    SHOW " ended afterwards", 0x800, [number], 0

    note "every 20 ms"
    mov word [calls], 0
    SET 20, 0, 1
    mov [number], ax
    PASS 9
    mov cx, 18
    mov dx, 27
    call called_about
    SHOW " ended", 0x800, [number], 0
    mov ax, [calls]
    mov [before], ax
    PASS 3
    mov ax, [calls]
    sub ax, [before]
    log " called after that", ax
    SHOW " ended again", 0x800, [number], 0

    note "every 5 ms with a resolution of 5"
    mov word [calls], 0
    SHOW " begin a period of 5", 0x810, 5, 0
    SET 5, 5, 1
    mov [number], ax
    PASS 9
    mov cx, 60                  ; a virtual machine misses some
    mov dx, 105
    call called_about
    SHOW " ended", 0x800, [number], 0
    SHOW " end the period", 0x814, 5, 0

    note "it stops itself"
    mov word [calls], 0
    mov word [stop_after], 3
    SET 10, 0, 1
    mov [number], ax
    PASS 4
    log " called", word [calls]
    log " stopped", word [stopped]
    mov word [stop_after], 0

    note "that cannot be"
    SET 0, 0, 0
    log " no time", ax
    mov dword [event + 4], 0
    SET 20, 0, 0
    mov [number], ax
    test ax, ax
    setnz al
    mov ah, 0
    log " no function has a number", ax
    SHOW " ended", 0x800, [number], 0
    mov word [event + 4], called
    MOV_SEGMENT ax, 1
    mov [event + 6], ax
    SHOW " end number 0", 0x800, 0, 0
    SHOW " end number 7777h", 0x800, 0x7777, 0

    note "as many as there can be"
    mov word [calls], 0
    xor si, si
.more:
    push si
    SET 60000, 0, 0
    pop si
    test ax, ax
    jz .full
    mov bx, si
    add bx, bx
    mov [numbers + bx], ax
    inc si
    cmp si, 100
    jb .more
.full:
    log " number of events", si
    mov word [ended], 0
.end_one:
    dec si
    js .all_ended
    mov bx, si
    add bx, bx
    push si
    mov cx, [numbers + bx]
    mov [number], cx
    SEND 0x800, [number], 0
    pop si
    test ax, ax
    jnz .end_one
    inc word [ended]
    jmp .end_one
.all_ended:
    log " ended", word [ended]
    ret

start:
    kernel InitTask
    kernel WaitEvent, 0
    TEXT 'TIMER.DRV'
    kernel LoadLibrary, ds, last_text
    mov [library], ax
    kernel GetExePtr, [library]
    mov [module], ax
    TEXT 'TIMER'
    kernel GetModuleHandle, ds, last_text
    sub ax, [module]
    log "loaded, under the name TIMER", ax
    TEXT 'DRIVERPROC'
    kernel GetProcAddress, [library], ds, last_text
    mov [driver], ax
    mov [driver + 2], dx

    ; What USER sends when a program opens the driver
    SHOW "load", 1, 0, 0
    SHOW "enable", 2, 0, 0
    SHOW "open", 3, 0, 0
    mov [place + 2], ds
    mov word [place], capabilities
    SHOW "capabilities", 0x80c, [place], 4
    log " the shortest", word [capabilities]
    log " the longest", word [capabilities + 2]
    SHOW " into another size", 0x80c, [place], 6
%macro PERIOD 1
    SHOW %strcat("a period of ", %str(%1)), 0x810, %1, 0
    SHOW " its end", 0x814, %1, 0
%endmacro
    PERIOD 0
    PERIOD 1
    PERIOD 10
    PERIOD 55
    PERIOD 56

    ; 9 ticks of the PC's clock are 494 ms.
    TIME
    mov [before], eax
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    mov bx, [es:0x6c]
.wait:
    mov ax, [es:0x6c]
    sub ax, bx
    cmp ax, 9
    jb .wait
    TIME
    sub eax, [before]
    cmp eax, 430
    jb .wrong
    cmp eax, 560
    ja .wrong
    note "the time is in milliseconds"
    jmp .done
.wrong:
    mov [before], eax
    logd "the time went on by", word [before + 2], word [before]
.done:
    call events
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
library: dw 0
module: dw 0
driver: dd 0
place: dd 0
before: dd 0
capabilities: times 3 dw 0
event: times 14 db 0            ; delay, resolution, function, the user's double word, flags
event_place: dd 0
arguments: times 8 dw 0         ; the last one first
calls: dw 0
stop_after: dw 0
stopped: dw 0xffff
its_flags: dw 0
number: dd 0
numbers: times 100 dw 0
ended: dw 0
MODULE_END
