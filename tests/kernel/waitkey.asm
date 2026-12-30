; SPDX-License-Identifier: GPL-2.0-or-later
; Changes a setting, then waits for keys without end, and logs them. Only for
; neo3x: what happens when no more can come, or when it ends meanwhile.
%define MODULE 'WAITKEY'
%include "ne.inc"
%include "kernel.inc"
%include "drivers.inc"
MODULE_REFERENCE KEYBOARD, 'KEYBOARD'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel GetCurrentTask
    mov [task], ax
    kernel WriteProfileString, ds, section_name, ds, setting, ds, value
    note "it waits"
%ifdef LATE                     ; ticks of the clock before it takes keys
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    mov bx, [es:0x6c]
    add bx, LATE
.early:
    cmp [es:0x6c], bx
    jne .early
%endif
    MOV_SEGMENT ax, 1
    keyboard Enable, ax, word key_event, ds, word state
    xor si, si
.next:
    cmp si, [count]
    je .wait
    log "a key", word [keys + si]
    add si, 2
    jmp .next
.wait:
    kernel WaitEvent, 0
    jmp .next

key_event:                      ; AX: the key, 8000h more when it is released
    push ds
    push bx
    push ax
    MOV_SEGMENT ax, 2
    mov ds, ax
    pop ax
    mov bx, [count]
    mov [keys + bx], ax
    add word [count], 2
    kernel PostEvent, word [task]
    pop bx
    pop ds
    retf

SEGMENT_AGAIN 2
section_name: db 'Test', 0
setting: db 'Kept', 0
value: db 'yes', 0
task: dw 0
count: dw 0
keys: times 32 dw 0
state: times 256 db 0
MODULE_END
