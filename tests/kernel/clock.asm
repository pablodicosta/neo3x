; SPDX-License-Identifier: GPL-2.0-or-later
; TIMER.DRV, which MMSYSTEM uses for its time: the answers to MMSYSTEM's
; messages, without timer events, which neo3x does not have yet.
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
MODULE_END
