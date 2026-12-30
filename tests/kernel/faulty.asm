; SPDX-License-Identifier: GPL-2.0-or-later
; Ends in the way that its argument says (boxes.asm).
%define MODULE 'FAULTY'
%include "ne.inc"
%include "kernel.inc"
%ifdef WITH_USER
%include "windows.inc"
%endif
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%macro CASE 2                   ; the letter, where it goes
    cmp byte [letter], %1
    je %2
%endmacro
start:
    mov al, [es:0x81]
    cmp al, ' '
    jne .first
    mov al, [es:0x82]
.first:
    mov [letter], al
    kernel InitTask
    kernel WaitEvent, 0
%ifdef WITH_USER
    user InitApp, di
%endif
    CASE 'p', bad_pointer
    CASE 'l', far_code
    CASE 'a', app_exit
    CASE 's', beyond_the_stack
    CASE 'q', quiet
    CASE 'x', fatal_exit
    CASE 'i', bad_instruction
    CASE 'd', division
    CASE 'u', undefined_function
    note "FAULTY: no such letter"
done:
    mov ax, 0x4c00
    int 0x21
bad_pointer:
    mov ax, 0x1234
    mov [0xfff0], ax            ; beyond the end of the segment
    log "it goes on", ax
    jmp done
quiet:
    kernel SetErrorMode, 2
    log "error mode at the start", ax
    jmp bad_pointer
beyond_the_stack:
    mov bp, 0xfff0
    mov ax, [bp]
    note "it goes on"
    jmp done
app_exit:
    TEXT 'It gives up.'
    kernel FatalAppExit, 0, ds, last_text
    note "it goes on"
fatal_exit:
    kernel FatalExit, 5
    note "it goes on"
division:
    xor cx, cx
    div cx
    note "it goes on"
    jmp done
bad_instruction:
    ud2
    note "it goes on"
far_code:
    CALL_SEGMENT 3, second_segment
undefined_function:
    CALL_SEGMENT 4, third_segment
    note "it goes on"
    jmp done
SEGMENT_AGAIN 2
letter: db 0
SEGMENT_BEGIN 3, CODE | MOVEABLE
second_segment:
    mov bx, 0xfff7
    mov es, bx
SEGMENT_BEGIN 4, CODE | MOVEABLE
third_segment:
    CALL_IMPORT KERNEL, 999     ; which no KERNEL has
    retf
MODULE_END
