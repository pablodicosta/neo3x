; SPDX-License-Identifier: GPL-2.0-or-later
; A CD with music through MCI: the original's MCICDA.DRV on neo3x's drive. The CD is
; programs.py's: a track with data, then three with 5, 4 and 3 seconds of sound.
%define MODULE 'ALBUMS'
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
%include "sound.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro MCI 1                    ; a command, and what it answers
    TEXT %1
    mov byte [answer], 0
    sound mciSendString, ds, last_text, ds, word answer, 200, [window]
    logd %1, dx, ax
    cmp byte [answer], 0
    je %%nothing
    logs '    says', ds, word answer
%%nothing:
%endmacro
%macro PASS 1                   ; ticks of 55 ms, in which messages are looked for
    mov word [ticks], %1
    call pass
%endmacro
pass:
    call now
    mov [begun], ax
.next:
    user PeekMessage, ds, word message, 0, 0, 0, 1
    test ax, ax
    jz .none
    user DispatchMessage, ds, word message
    cmp word [message + 2], 0x3b9 ; MM_MCINOTIFY
    jne .next
    log '    told', word [message + 4]
    jmp .next
.none:
    call now
    sub ax, [begun]
    cmp ax, [ticks]
    jb .next
    ret
now:
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    mov ax, [es:0x6c]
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
    MCI 'open cdaudio alias cd wait'
    MCI 'capability cd can play'
    MCI 'capability cd can eject'
    MCI 'status cd media present'
    MCI 'status cd ready'
    MCI 'status cd mode'
    MCI 'status cd number of tracks'
    MCI 'status cd time format'
    MCI 'status cd length'
    MCI 'status cd position'
    MCI 'status cd current track'
    MCI 'set cd time format milliseconds'
    MCI 'status cd length'
    MCI 'set cd time format msf'
    MCI 'status cd length track 1'
    MCI 'status cd length track 2'
    MCI 'status cd length track 4'
    MCI 'status cd position track 1'
    MCI 'status cd position track 2'
    MCI 'status cd position track 3'
    MCI 'status cd position track 5'
    MCI 'set cd time format tmsf'
    MCI 'status cd position track 3'
    MCI 'play cd from 2 to 3 notify'
    PASS 30
    MCI 'status cd mode'
    MCI 'status cd current track'
    MCI 'pause cd'
    MCI 'status cd mode'
    MCI 'play cd'               ; goes on
    MCI 'status cd mode'
    MCI 'stop cd'
    MCI 'status cd mode'
    MCI 'play cd from 4 notify'
    PASS 75
    MCI 'status cd mode'
    MCI 'play cd from 1'        ; the data
    MCI 'status cd mode'
    MCI 'seek cd to start'
    MCI 'status cd position'
    MCI 'play cd from 9'
    MCI 'play cd from 3 to 4 notify'
    PASS 20
    MCI 'play cd from 2 to 3'   ; in place of that one
    PASS 10
    MCI 'stop cd'
    MCI 'set cd door open'
    MCI 'close cd'
    note 'end'
    mov ax, 0x4c00
    int 0x21
SEGMENT_AGAIN 2
instance: dw 0
window: dw 0
ticks: dw 0
begun: dw 0
message: times 18 db 0
answer: times 200 db 0
MODULE_END
