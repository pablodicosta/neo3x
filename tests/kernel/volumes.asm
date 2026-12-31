; SPDX-License-Identifier: GPL-2.0-or-later
; The volume of the devices, which belongs to the device: a program asks for it and
; changes it without opening it. The drivers on Windows' disks have none: the answers
; are as Microsoft's description of such drivers says.
%define MODULE 'VOLUMES'
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
%include "sound.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro VOLUME 1                 ; wave or midi
    sound %1OutGetVolume, 0, ds, word volume
    logd " volume", word [volume + 2], word [volume]
    log "  asked", ax
%endmacro
%macro DEVICE 2                 ; the same, and what opens it
    note %str(%1)
    VOLUME %1
    sound %1OutSetVolume, 0, dword 0x40008000
    log " changed", ax
    VOLUME %1
    sound %2
    log " opened", ax
    VOLUME %1
    sound %1OutSetVolume, 0, dword 0x20001000
    log " changed", ax
    sound %1OutClose, [device]
    log " closed", ax
    VOLUME %1
    sound %1OutSetVolume, 0, dword -1
    log " changed back", ax
%endmacro

start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, [instance]
    sound sndPlaySound, dword 0, 0 ; the one of Windows' start
    DEVICE wave, {waveOutOpen, ds, word device, 0, ds, word format, dword 0, dword 0, dword 0}
    DEVICE midi, {midiOutOpen, ds, word device, 0, dword 0, dword 0, dword 0}
    note "end"
    user ExitWindows, dword 0, 0

SEGMENT_AGAIN 2
instance: dw 0
device: dw 0
volume: dd 0
format: dw 1, 1                 ; PCM, one channel, 11025 samples of a byte
    dd 11025, 11025
    dw 1, 8
MODULE_END
