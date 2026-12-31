; SPDX-License-Identifier: GPL-2.0-or-later
; What MCI tells a program about music: when it plays, is stopped, is closed while
; it plays, and has come to its end.
%define MODULE 'TELLS'
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
%include "sound.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
MCI_OPEN equ 0x803
MCI_CLOSE equ 0x804
MCI_PLAY equ 0x806
MCI_SEEK equ 0x807
MCI_STOP equ 0x808
MCI_STATUS equ 0x814
NOTIFY equ 1
%macro MCI 3                    ; message, flags, title
    mov ax, [window]
    mov [parameters], ax
    sound mciSendCommand, [device], %1, dword %2, ds, word parameters
    logd %3, dx, ax
%endmacro
%macro PASS 1                   ; ticks of 55 ms, in which messages are looked for
    mov word [ticks], %1
    call pass
%endmacro
pass:
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    mov ax, [es:0x6c]
    mov [begun], ax
.next:
    user PeekMessage, ds, word message, 0, 0, 0, 1
    test ax, ax
    jz .none
    cmp word [message + 2], 0x3b9
    jne .next
    log "    told", word [message + 4]
    mov ax, [message + 6]
    sub ax, [device]
    log "      device less this one", ax
    jmp .next
.none:
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    mov ax, [es:0x6c]
    sub ax, [begun]
    cmp ax, [ticks]
    jb .next
    ret
%macro STATUS 2                 ; item, title
    mov dword [parameters + 8], %1
    MCI MCI_STATUS, 0x100, %2
    logd "    it is", word [parameters + 6], word [parameters + 4]
%endmacro
open:
    mov word [parameters + 4], 0
    mov word [parameters + 8], kind
    mov [parameters + 10], ds
    mov word [parameters + 12], file
    mov [parameters + 14], ds
    mov word [device], 0
    MCI MCI_OPEN, 0x2200, " open"
    mov ax, [parameters + 4]
    mov [device], ax
    ret

start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, [instance]
    sound sndPlaySound, dword 0, 0
    TEXT 'static'
    user CreateWindow, ds, last_text, ds, last_text, dword 0, 0, 0, 10, 10, 0, 0, [instance], dword 0
    mov [window], ax

    note "closed while it plays"
    call open
    STATUS 4, " mode"
    MCI MCI_PLAY, NOTIFY, " play"
    PASS 30
    STATUS 4, " mode"
    MCI MCI_CLOSE, 0, " close"
    PASS 10

    note "stopped"
    call open
    MCI MCI_PLAY, NOTIFY, " play"
    PASS 20
    MCI MCI_STOP, 0, " stop"
    PASS 5
    STATUS 4, " mode"
    MCI MCI_PLAY, NOTIFY, " play again"
    PASS 10
    MCI MCI_PLAY, NOTIFY, " play while it plays"
    PASS 10
    MCI MCI_CLOSE, 0, " close"
    PASS 5

    note "to the end"
    call open
    STATUS 1, " length"
    mov eax, [parameters + 4]
    sub eax, 60
    mov [parameters + 4], eax   ; from there
    MCI MCI_PLAY, NOTIFY | 4, " play the last bit"
    PASS 150
    STATUS 4, " mode"
    MCI MCI_CLOSE, 0, " close"
    PASS 5
    note "end"
    user ExitWindows, dword 0, 0

SEGMENT_AGAIN 2
instance: dw 0
window: dw 0
device: dw 0
ticks: dw 0
begun: dw 0
parameters: times 12 dw 0
message: times 9 dw 0
kind: db "sequencer", 0
file: db "C:\WINDOWS\CANYON.MID", 0
MODULE_END
