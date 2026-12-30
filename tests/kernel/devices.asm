; SPDX-License-Identifier: GPL-2.0-or-later
; SOUND and COMM without a device: how many bytes of arguments each function
; takes, and what it returns for a port that is not open. And under which names
; the drivers are found.
%define MODULE 'DEVICES'
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE SOUND, 'SOUND'
MODULE_REFERENCE COMM, 'COMM'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

; Logs how many bytes the function leaves on the stack.
%macro TAKES 3-*                ; module, ordinal, name, arguments
    mov [before], sp
    times 4 push word 0
    mov [pushed], sp
    %if %0 > 3
        CALL_WITH %1, %2, %{4:-1}
    %else
        CALL_WITH %1, %2
    %endif
    mov [result], ax
    mov ax, sp
    mov sp, [before]
    sub ax, [pushed]
    log %3, ax
%endmacro
; And what it returns
%macro ASK 3-*
    TAKES %{1:-1}
    log " AX", word [result]
%endmacro

%macro FIND 1                   ; by the name of the file or of the module
    TEXT %1
    kernel LoadLibrary, ds, last_text
    mov [result], ax
    kernel GetModuleFileName, ax, ds, word block, 64
    logs %1, ds, word block
    kernel FreeLibrary, word [result]
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    FIND 'DISPLAY.drv'
    FIND 'VGA.DRV'
    FIND 'SOUND.DRV'
    FIND 'KEYBOARD'
    FIND 'MOUSE.DRV'
    FIND 'SYSTEM.DLL'
    FIND 'COMM.DRV'
    FIND 'KERNEL.DLL'
    push ds
    pop es
    mov di, block
    mov cx, 32
    xor ax, ax
    cld
    rep stosw
    mov byte [block], 9         ; a DCB for a port that nobody has
    ASK COMM, 1, 'inicom', ds, word block
    ASK COMM, 2, 'setcom', ds, word block
    ASK COMM, 3, 'setque', 9, ds, word block
    ASK COMM, 4, 'reccom', 9
    ASK COMM, 5, 'sndcom', 9, 65
    ASK COMM, 6, 'ctx', 9, 65
    ASK COMM, 7, 'trmcom', 9
    ASK COMM, 8, 'stacom', 9, ds, word block
    ASK COMM, 9, 'cextfcn', 9, 1
    ASK COMM, 10, 'cflush', 9, 0
    ASK COMM, 11, 'cevt', 9, 1
    ASK COMM, 12, 'cevtGet', 9, 1
    ASK COMM, 13, 'csetbrk', 9
    ASK COMM, 14, 'cclrbrk', 9
    ASK COMM, 15, 'getdcb', 9
    log " DX", dx
    TAKES COMM, 17, 'SuspendOpenCommPorts'
    TAKES COMM, 18, 'ReactivateOpenCommPorts'
    ASK COMM, 19, 'CommWriteString', 9, ds, word block, 1
    ASK COMM, 20, 'ReadCommString', 9, ds, word block, 1
    ASK COMM, 100, 'EnableNotification', 9, 0, 0, 0
    ASK SOUND, 3, 'SetVoiceQueueSize', 1, 192
    ASK SOUND, 4, 'SetVoiceNote', 1, 0, 4, 0
    ASK SOUND, 5, 'SetVoiceAccent', 1, 120, 128, 0, 0
    ASK SOUND, 6, 'SetVoiceEnvelope', 1, 0, 0
    ASK SOUND, 7, 'SetSoundNoise', 0, 1
    ASK SOUND, 8, 'SetVoiceSound', 1, 0, 100, 1
    ASK SOUND, 10, 'StopSound'
    ASK SOUND, 12, 'SyncAllVoices'
    ASK SOUND, 13, 'CountVoiceNotes', 1
    ASK SOUND, 14, 'GetThresholdEvent'
    ASK SOUND, 15, 'GetThresholdStatus'
    ASK SOUND, 16, 'SetVoiceThreshold', 1, 0
    TAKES SOUND, 1, 'OpenSound'
    ASK SOUND, 9, 'StartSound'
    TAKES SOUND, 2, 'CloseSound'
    TAKES SOUND, 17, 'DoBeep', 0
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
before: dw 0
pushed: dw 0
result: dw 0
block: times 64 db 0
MODULE_END
