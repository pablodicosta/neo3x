; SPDX-License-Identifier: GPL-2.0-or-later
; MIDI output through MMSYSTEM: single messages, blocks, who is told, and errors.
%define MODULE 'TUNES'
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
SIZE equ 28                     ; of a MIDIHDR
FLAGS equ 16

%macro OPEN 3                   ; device, flags, title
    sound midiOutOpen, ds, word tune, %1, dword [told_place], dword 0x12345678, dword %2
    log %3, ax
%endmacro
%macro SEND 2                   ; message, title
    sound midiOutShortMsg, [tune], dword %1
    log %2, ax
%endmacro
%macro BLOCK 2                  ; function, title
    sound %1, [tune], ds, word header, SIZE
    log %2, ax
    logd "  flags", word [header + FLAGS + 2], word [header + FLAGS]
%endmacro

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
    logd "    the program's", word [es:di + 10], word [es:di + 8]
    mov ax, [es:di + 14]
    sub ax, [tune]
    log "    device less this one", ax
    mov ax, [es:di + 4]
    test ax, ax
    jz .no_block
    sub ax, header
    log "    the block", ax
.no_block:
    add di, 16
    loop .next
.done:
    ret

function:                       ; the address of the function that is told
    dw 0xffff, 0
    RELOCATION 3, 1, function, LIBTOLD, 1

start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, [instance]
    mov eax, [cs:function]
    mov [told_place], eax
    mov word [header], block
    mov [header + 2], ds
    mov dword [header + 4], block_end - block

    sound midiOutGetNumDevs
    log "devices", ax
%assign device 0
%rep 2                          ; the device, and the MIDI Mapper
    note %strcat("device ", %str(device))
    mov dword [header + FLAGS], 0
    OPEN device, CALLBACK_FUNCTION, " open"
    call show_events
    sound midiOutOpen, ds, word other, device, dword 0, dword 0, dword 0
    log " open once more", ax
    SEND 0x000000c0 + 12, " an instrument"
    SEND 0x00403c90 + 12, " a note"
    SEND 0x00003c90 + 12, " and its end"
    SEND 0x0000003c, " no status"
    BLOCK midiOutLongMsg, " a block that is not prepared"
    BLOCK midiOutPrepareHeader, " prepare"
    BLOCK midiOutPrepareHeader, " again"
    BLOCK midiOutLongMsg, " play it"
    call show_events
    BLOCK midiOutUnprepareHeader, " unprepare"
    sound midiOutReset, [tune]
    log " reset", ax
    sound midiOutClose, [tune]
    log " close", ax
    call show_events
    sound midiOutClose, [tune]
    log " again", ax
    %assign device device - 1
%endrep
    note "others"
    SEND 0x00403c90, " a message without a device"
    OPEN 7, 0, " a device that is not there"
    note "end"
    user ExitWindows, dword 0, 0

SEGMENT_AGAIN 2
instance: dw 0
tune: dw 0
other: dw 0
told_place: dd 0
header: times SIZE db 0
block: db 0xf0, 0x7e, 0x7f, 9, 1, 0xf7 ; General MIDI on
block_end:
MODULE_END
