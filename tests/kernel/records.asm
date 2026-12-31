; SPDX-License-Identifier: GPL-2.0-or-later
; Recording through MMSYSTEM: when buffers are given back and how full, who is told,
; stop, reset and errors.
%define MODULE 'RECORDS'
%define HEAP_SIZE 0x1000
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
%include "sound.inc"
MODULE_REFERENCE LIBTOLD, 'LIBTOLD'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
SPEED equ 11025                 ; samples of one byte a second
LENGTH equ 2000                 ; bytes of a buffer: 181 ms
BUFFERS equ 3
RECORDED equ 8                  ; in a WAVEHDR

%macro PASS 1                   ; ticks of 55 ms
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

%macro OPEN 3                   ; flags, what is told, title
    sound waveInOpen, ds, word wave, 0, ds, word format, dword %2, dword 0x12345678, dword %1
    log %3, ax
%endmacro
%macro BLOCK 3                  ; its number, function, title
    sound %2, [wave], ds, word headers + %1 * HEADER_SIZE, HEADER_SIZE
    log %3, ax
%endmacro
%macro SHOW 1                   ; a buffer
    logd %strcat("  flags of buffer ", %str(%1)), word [headers + %1 * HEADER_SIZE + HEADER_FLAGS + 2], word [headers + %1 * HEADER_SIZE + HEADER_FLAGS]
%endmacro
; Whether a buffer has something in it, but is not full
%macro FILLED 1
    mov eax, [headers + %1 * HEADER_SIZE + RECORDED]
    call how_full
    log %strcat("  buffer ", %str(%1), ": 0 empty, 1 in part, 2 full"), ax
%endmacro
how_full:
    xor bx, bx
    test eax, eax
    jz .done
    inc bx
    cmp eax, LENGTH
    jb .done
    inc bx
.done:
    mov ax, bx
    ret

show_events:                    ; what the function in LIBTOLD has noted
    CALL_IMPORT LIBTOLD, 2
    mov es, dx
    mov di, ax
    mov cx, [es:di]
    mov word [es:di], 0
    add di, 2
    jcxz .done
.next:
    log "  told", word [es:di + 12]
    mov ax, [es:di + 4]
    test ax, ax
    jz .no_block
    sub ax, headers
    shr ax, 5
    log "    buffer", ax
.no_block:
    logd "    the program's", word [es:di + 10], word [es:di + 8]
    add di, 16
    loop .next
.done:
    ret

function:                       ; the address of the function that is told
    dw 0xffff, 0
    RELOCATION 3, 1, function, LIBTOLD, 1

make_headers:
    mov cx, BUFFERS
    mov di, headers
    mov ax, sounds
.next:
    mov [di], ax
    mov [di + 2], ds
    mov dword [di + HEADER_LENGTH], LENGTH
    mov dword [di + RECORDED], 0
    mov dword [di + HEADER_FLAGS], 0
    add ax, LENGTH
    add di, HEADER_SIZE
    loop .next
    ret

start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, [instance]
    mov eax, [cs:function]
    mov [told_place], eax
    sound sndPlaySound, dword 0, 0  ; the sound at the start of Windows ends
    call make_headers
    sound waveInGetNumDevs
    log "devices", ax
    OPEN WAVE_FORMAT_QUERY, 0, "11025 Hz, 8 bits"
    mov word [format], 0x7777
    OPEN WAVE_FORMAT_QUERY, 0, "a kind that nobody knows"
    mov word [format], 1

    note "two buffers"
    OPEN CALLBACK_FUNCTION, [told_place], " open"
    call show_events
    sound waveInOpen, ds, word other, 0, ds, word format, dword 0, dword 0, dword 0
    log " open once more", ax
    BLOCK 0, waveInAddBuffer, " one that is not prepared"
    BLOCK 0, waveInPrepareHeader, " prepare"
    BLOCK 1, waveInPrepareHeader, " prepare"
    BLOCK 2, waveInPrepareHeader, " prepare"
    SHOW 0
    BLOCK 0, waveInAddBuffer, " add"
    BLOCK 1, waveInAddBuffer, " add"
    SHOW 0
    PASS 6
    call show_events
    FILLED 0
    sound waveInClose, [wave]
    log " close with buffers", ax
    sound waveInStart, [wave]
    log " start", ax
    sound waveInStart, [wave]
    log " again", ax
    PASS 20
    call show_events
    SHOW 0
    FILLED 0
    FILLED 1

    note "stopped in the middle"
    BLOCK 0, waveInAddBuffer, " add"
    BLOCK 1, waveInAddBuffer, " add"
    PASS 2
    sound waveInStop, [wave]
    log " stop", ax
    PASS 6
    call show_events
    SHOW 0
    FILLED 0
    SHOW 1
    sound waveInStop, [wave]
    log " again", ax
    call show_events

    note "reset"
    sound waveInReset, [wave]
    log " reset", ax
    call show_events
    SHOW 1
    FILLED 1
    mov word [time], TIME_BYTES
    sound waveInGetPosition, [wave], ds, word time, 8
    log " position", ax
    logd "  it is", word [time + 4], word [time + 2]

    note "the end"
    BLOCK 0, waveInUnprepareHeader, " unprepare"
    BLOCK 1, waveInUnprepareHeader, " unprepare"
    BLOCK 2, waveInUnprepareHeader, " unprepare"
    sound waveInClose, [wave]
    log " close", ax
    call show_events
    sound waveInClose, [wave]
    log " again", ax
    note "end"
    user ExitWindows, dword 0, 0

SEGMENT_AGAIN 2
instance: dw 0
wave: dw 0
other: dw 0
told_place: dd 0
format: dw 1, 1
    dd SPEED, SPEED
    dw 1, 8
time: times 4 dw 0
headers: times BUFFERS * HEADER_SIZE db 0
sounds: times LENGTH * BUFFERS db 0
MODULE_END
