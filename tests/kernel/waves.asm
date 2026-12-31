; SPDX-License-Identifier: GPL-2.0-or-later
; Wave output through MMSYSTEM: when blocks are done and who is told, positions,
; pause, loops, reset, and errors. The function that is told runs as an interrupt.
%define MODULE 'WAVES'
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
LENGTH equ 3000                 ; bytes of a block: 272 ms
BLOCKS equ 3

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

%macro OPEN 3                   ; flags, what is told, title
    sound waveOutOpen, ds, word wave, -1, ds, word format, dword %2, dword 0x12345678, dword %1
    log %3, ax
%endmacro
%macro BLOCK 2                  ; its number, function
    sound %2, [wave], ds, word headers + %1 * HEADER_SIZE, HEADER_SIZE
%endmacro
%macro SHOW_FLAGS 1
    logd %strcat("  flags of block ", %str(%1)), word [headers + %1 * HEADER_SIZE + HEADER_FLAGS + 2], word [headers + %1 * HEADER_SIZE + HEADER_FLAGS]
%endmacro
%macro POSITION 2               ; kind, title
    mov word [time], %1
    sound waveOutGetPosition, [wave], ds, word time, 8
    log %strcat("  position in ", %2), ax
    log "    kind", word [time]
    logd "    it is", word [time + 4], word [time + 2]
%endmacro
; Whether the position in bytes lies between two numbers
%macro POSITION_BETWEEN 2
    mov word [time], TIME_BYTES
    sound waveOutGetPosition, [wave], ds, word time, 8
    mov eax, [time + 2]
    cmp eax, %1
    jb %%wrong
    cmp eax, %2
    ja %%wrong
    note %strcat("  position from ", %1, " to ", %2)
    jmp %%done
%%wrong:
    logd %strcat("  position not from ", %1, " to ", %2), word [time + 4], word [time + 2]
%%done:
%endmacro

; What the function in LIBTOLD has noted
show_events:
    CALL_IMPORT LIBTOLD, 2
    mov es, dx
    mov di, ax
    mov cx, [es:di]
    mov word [es:di], 0
    add di, 2
    jcxz .done
.next:
    log "  told", word [es:di + 12]
    mov ax, [es:di + 4]         ; the header of the block, or 0
    test ax, ax
    jz .no_block
    sub ax, headers
    shr ax, 5
    log "    block", ax
.no_block:
    logd "    the program's", word [es:di + 10], word [es:di + 8]
    mov ax, [es:di + 14]
    sub ax, [wave]
    log "    device less this one", ax
    add di, 16
    loop .next
.done:
    ret

function:                       ; the address of the function that is told
    dw 0xffff, 0
    RELOCATION 3, 1, function, LIBTOLD, 1

make_blocks:                    ; each a wave of another length
    push ds
    pop es
    cld
    mov di, sounds
    mov cx, LENGTH * BLOCKS
    xor bx, bx
.next:
    mov ax, bx
    xor dx, dx
    mov si, LENGTH
    div si
    inc ax
    mul bl                      ; a sawtooth: steps of 1, 2, 3
    stosb
    inc bx
    loop .next
    mov cx, BLOCKS
    mov di, headers
    mov ax, sounds
.header:
    mov [di], ax
    mov [di + 2], ds
    mov dword [di + HEADER_LENGTH], LENGTH
    mov dword [di + HEADER_FLAGS], 0
    mov dword [di + HEADER_LOOPS], 0
    add ax, LENGTH
    add di, HEADER_SIZE
    loop .header
    ret

; Plays two blocks and closes the device; shows the messages of this kind that come.
two_blocks:
    mov dword [headers + HEADER_FLAGS], 0
    BLOCK 0, waveOutPrepareHeader
    BLOCK 1, waveOutPrepareHeader
    BLOCK 0, waveOutWrite
    BLOCK 1, waveOutWrite
    PASS 20
    BLOCK 0, waveOutUnprepareHeader
    BLOCK 1, waveOutUnprepareHeader
    sound waveOutClose, [wave]
    log " close", ax
.next:
    user PeekMessage, ds, word message, 0, 0, 0, 1
    test ax, ax
    jz .done
    mov ax, [message + 2]
    cmp ax, 0x3bb
    jb .next
    cmp ax, 0x3bd
    ja .next
    log "  message", ax
    mov ax, [message]
    test ax, ax
    setnz al
    mov ah, 0
    log "    to a window", ax
    mov ax, [message + 4]
    sub ax, [wave]
    log "    device less this one", ax
    mov ax, [message + 6]
    test ax, ax
    jz .next
    sub ax, headers
    shr ax, 5
    log "    block", ax
    jmp .next
.done:
    ret

prepare_all:
%assign number 0
%rep BLOCKS
    BLOCK number, waveOutPrepareHeader
    %assign number number + 1
%endrep
    ret
unprepare_all:
%assign number 0
%rep BLOCKS
    BLOCK number, waveOutUnprepareHeader
    %assign number number + 1
%endrep
    ret

start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, [instance]
    mov eax, [cs:function]
    mov [told_place], eax
    sound sndPlaySound, dword 0, 0  ; the sound at the start of Windows ends
    call make_blocks
    sound waveOutGetNumDevs
    log "devices", ax

    note "may it be opened"
    OPEN WAVE_FORMAT_QUERY, 0, " 11025 Hz, 8 bits"
    mov word [format], 0x7777
    OPEN WAVE_FORMAT_QUERY, 0, " a kind that nobody knows"
    mov word [format], 1

    note "three blocks"
    OPEN CALLBACK_FUNCTION, [told_place], " open"
    call show_events
    BLOCK 0, waveOutWrite
    log " a block that is not prepared", ax
    BLOCK 0, waveOutPrepareHeader
    log " prepare", ax
    SHOW_FLAGS 0
    BLOCK 0, waveOutPrepareHeader
    log " again", ax
    call prepare_all
    POSITION TIME_BYTES, "bytes"
    BLOCK 0, waveOutWrite
    log " write", ax
    SHOW_FLAGS 0
    BLOCK 0, waveOutUnprepareHeader
    log " unprepare one that plays", ax
    BLOCK 1, waveOutWrite
    BLOCK 2, waveOutWrite
    sound waveOutOpen, ds, word other, -1, ds, word format, dword 0, dword 0, dword 0
    log " open once more", ax
    sound waveOutClose, [wave]
    log " close while it plays", ax
    call show_events
    PASS 7                      ; 385 ms, 4245 bytes; a card's driver counts in halves of its buffer
    POSITION_BETWEEN 3000, 8192
    PASS 12
    call show_events
    SHOW_FLAGS 0
    SHOW_FLAGS 2
    POSITION TIME_BYTES, "bytes"
    POSITION TIME_SAMPLES, "samples"
    POSITION TIME_MS, "milliseconds"
    POSITION 8, "SMPTE"

    note "reset"
    BLOCK 0, waveOutWrite
    BLOCK 1, waveOutWrite
    BLOCK 2, waveOutWrite
    PASS 2
    sound waveOutReset, [wave]
    log " reset", ax
    call show_events
    SHOW_FLAGS 1
    POSITION TIME_BYTES, "bytes"

    note "paused"
    sound waveOutPause, [wave]
    log " pause", ax
    BLOCK 0, waveOutWrite
    BLOCK 1, waveOutWrite
    PASS 8
    POSITION TIME_BYTES, "bytes"
    call show_events
    sound waveOutRestart, [wave]
    log " restart", ax
    PASS 3
    sound waveOutPause, [wave]
    mov word [time], TIME_BYTES
    sound waveOutGetPosition, [wave], ds, word time, 8
    mov eax, [time + 2]
    mov [before], eax
    PASS 4
    mov word [time], TIME_BYTES
    sound waveOutGetPosition, [wave], ds, word time, 8
    mov eax, [time + 2]
    sub eax, [before]
    mov [before], eax
    logd " it stands still", word [before + 2], word [before]
    sound waveOutReset, [wave]
    call show_events
    BLOCK 0, waveOutWrite       ; reset ends the pause
    PASS 20
    call show_events

    note "a loop of one block, three times, and one after it"
    sound waveOutReset, [wave]
    mov dword [headers + HEADER_LOOPS], 3
    or word [headers + HEADER_FLAGS], BEGIN_LOOP | END_LOOP
    BLOCK 0, waveOutWrite
    BLOCK 1, waveOutWrite
    PASS 35
    call show_events
    POSITION TIME_BYTES, "bytes"

    note "a loop that is broken"
    sound waveOutReset, [wave]
    mov dword [headers + HEADER_LOOPS], 50
    BLOCK 0, waveOutWrite
    PASS 2
    sound waveOutBreakLoop, [wave]
    log " break", ax
    PASS 20
    call show_events
    sound waveOutBreakLoop, [wave]
    log " break without a loop", ax

    note "the end"
    call unprepare_all
    SHOW_FLAGS 1
    sound waveOutClose, [wave]
    log " close", ax
    call show_events
    sound waveOutClose, [wave]
    log " again", ax
    sound waveOutReset, 0x7777
    log " reset what is not there", ax

    note "the position at the moment when a block is done"
    OPEN 0, 0, " open"
    mov dword [headers + HEADER_LOOPS], 0
    mov dword [headers + HEADER_FLAGS], 0
    BLOCK 0, waveOutPrepareHeader
    BLOCK 0, waveOutWrite
.wait_until_done:
    test byte [headers + HEADER_FLAGS], HEADER_DONE
    jz .wait_until_done
    POSITION TIME_BYTES, "bytes"
    BLOCK 0, waveOutUnprepareHeader
    sound waveOutClose, [wave]

    note "told by messages to a window"
    TEXT 'static'
    user CreateWindow, ds, last_text, ds, last_text, dword 0, 0, 0, 10, 10, 0, 0, [instance], dword 0
    mov [window], ax
    test ax, ax
    setnz al
    mov ah, 0
    log " there is a window", ax
    OPEN CALLBACK_WINDOW, [window], " open"
    call two_blocks
    note "to a task"
    kernel GetCurrentTask
    mov [window], ax
    OPEN CALLBACK_TASK, [window], " open"
    call two_blocks

    note "sounds from files"
    TEXT 'C:\WINDOWS\DING.WAV'
    sound sndPlaySound, ds, last_text, 0
    log " at once", ax
    TEXT 'C:\WINDOWS\CHORD.WAV'
    sound sndPlaySound, ds, last_text, 1
    log " meanwhile", ax
    TEXT 'C:\WINDOWS\DING.WAV'
    sound sndPlaySound, ds, last_text, 0x11
    log " another one, not to stop it", ax
    sound sndPlaySound, dword 0, 0
    log " silence", ax
    TEXT 'C:\NOTHERE.WAV'
    sound sndPlaySound, ds, last_text, 2
    log " that is not there", ax
    note "end"
    user ExitWindows, dword 0, 0

SEGMENT_AGAIN 2
instance: dw 0
wave: dw 0
other: dw 0
window: dd 0
message: times 9 dw 0
told_place: dd 0
format: dw 1, 1
    dd SPEED, SPEED
    dw 1, 8
time: times 4 dw 0
before: dd 0
headers: times BLOCKS * HEADER_SIZE db 0
sounds: times LENGTH * BLOCKS db 0
MODULE_END
