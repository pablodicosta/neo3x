; SPDX-License-Identifier: GPL-2.0-or-later
; What KEYBOARD and MOUSE tell the functions that they are given (USER's, in
; Windows; here the program's own) when keys are pressed and the mouse moves.
; It asks for that input itself: tools/w31run.py, "@".
%define MODULE 'INPUT'
%include "ne.inc"
%include "kernel.inc"
%include "drivers.inc"
MODULE_REFERENCE KEYBOARD, 'KEYBOARD'
MODULE_REFERENCE MOUSE, 'MOUSE'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

MOST_EVENTS equ 64
EVENT_SIZE equ 16

; Asks for the input, then for F11, and logs all that came up to that.
%macro INPUT 2                  ; title, line
    note %1
    TEXT %2, 13, 10
    mov dx, last_text
    call ask
    TEXT '@keys 57 D7', 13, 10
    mov dx, last_text
    call ask
    call log_events
%endmacro

%macro BIOS_FLAGS 1              ; title: the byte with the Shift keys and the locks
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    mov al, [es:0x17]
    mov ah, 0
    log %1, ax
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    MOV_SEGMENT ax, 1
    mov [code], ax
    mouse Inquire, ds, word information
    log "MOUSE Inquire", ax
    logm " information", ds, word information, 16
    ; All locks off, whatever the session before left
    keyboard ToAscii, 0, 0, ds, word state, ds, word characters, 0
    keyboard Enable, word [code], word key_event, ds, word state
    mouse Enable, word [code], word mouse_event

    BIOS_FLAGS "BIOS at the start"
    INPUT "A", '@keys 1E 9E'
    INPUT "A, held", '@keys 1E 1E 1E 9E'
    INPUT "Shift and Right Shift", '@keys 2A 1E 9E AA 36 B6'
    INPUT "Ctrl and Right Ctrl", '@keys 1D 9D E01D E09D'
    INPUT "Alt and Right Alt", '@keys 38 1E 9E B8 E038 E0B8'
    INPUT "Esc, Tab, Enter, Space, Backspace", '@keys 01 81 0F 8F 1C 9C 39 B9 0E 8E'
    INPUT "Num Enter, Num /, Num *, Num -, Num +", '@keys E01C E09C E035 E0B5 37 B7 4A CA 4E CE'
    INPUT "the arrows", '@keys E048 E0C8 E04B E0CB E04D E0CD E050 E0D0'
    INPUT "Insert, Delete, Home, End, Page Up, Page Down", '@keys E052 E0D2 E053 E0D3 E047 E0C7 E04F E0CF E049 E0C9 E051 E0D1'
    INPUT "Num 7, 4, 5, 0, Del", '@keys 47 C7 4B CB 4C CC 52 D2 53 D3'
    INPUT "Caps Lock, Scroll Lock, F1, F10, F12", '@keys 3A BA 46 C6 3B BB 44 C4 58 D8'
    BIOS_FLAGS "BIOS with Caps Lock and Scroll Lock"
    INPUT "Num Lock", '@keys 45 C5'
    BIOS_FLAGS "BIOS"
    logm "state of Num Lock", ds, word state + 0x90, 1
    INPUT "Num 7, 4, 5, 0, Del", '@keys 47 C7 4B CB 4C CC 52 D2 53 D3'
    INPUT "the same with Shift", '@keys 2A 47 C7 4B CB 53 D3 AA'
    INPUT "Shift released first", '@keys 2A 47 AA C7'
    INPUT "Shift pressed after Num 7", '@keys 47 2A C7 AA'
    INPUT "with Right Shift", '@keys 36 47 C7 B6'
    INPUT "with both", '@keys 2A 36 47 C7 B6 AA'
    INPUT "with two keys, and held", '@keys 2A 47 4B 4B C7 CB AA'
    INPUT "Num -, Num Enter, Num / with Shift", '@keys 2A 4A CA E01C E09C E035 E0B5 AA'
    INPUT "Home, Left, Delete", '@keys E047 E0C7 E04B E0CB E053 E0D3'
    INPUT "and with Shift", '@keys 2A E047 E0C7 AA'
    ; As USER does it: the function keeps the state of the keys.
    mov byte [keep_state], 1
    INPUT "Num Lock, with the state kept", '@keys 45 C5'
    INPUT "Num 7, 4, 5, 0, Del", '@keys 47 C7 4B CB 4C CC 52 D2 53 D3'
    INPUT "the same with Shift", '@keys 2A 47 C7 4B CB 53 D3 AA'
    INPUT "Home, Left, Delete", '@keys E047 E0C7 E04B E0CB E053 E0D3'
    INPUT "Num Lock again, Num 7", '@keys 45 C5 47 C7'
    INPUT "Ctrl+C", '@keys 1D 2E AE 9D'
    INPUT "the key next to the left Shift", '@keys 56 D6'
    ; The driver leaves the character of such a number to USER.
    INPUT "Alt+1 3 2", '@keys 38 4F CF 51 D1 50 D0 B8'
    keyboard ToAscii, 0x12, 0x8038, ds, word state, ds, word characters, 0
    log "ToAscii", ax
    INPUT "Pause", '@keys E046 E0C6'
    INPUT "Ctrl+Pause", '@keys 1D E046 E0C6 9D'
    INPUT "Ctrl+Num Lock", '@keys 1D 45 C5 9D'
    INPUT "Print Screen", '@keys E037 E0B7'
    ; QEMU's keyboard also releases and presses Alt around it, as some do.
    mov byte [left_out], 0x12
    INPUT "Alt+Print Screen, without Alt", '@keys 38 54 D4 B8'
    mov byte [left_out], 0
    INPUT "Windows keys and Menu", '@keys E05B E0DB E05C E0DC E05D E0DD'

    INPUT "Shift, Ctrl and Alt held", '@keys 2A 1D 38'
    BIOS_FLAGS "BIOS"
    INPUT "and released", '@keys AA 9D B8'
    BIOS_FLAGS "BIOS"
    INPUT "the right ones", '@keys 36 E01D E038'
    BIOS_FLAGS "BIOS"
    INPUT "and both", '@keys 2A 1D 38'
    BIOS_FLAGS "BIOS"
    INPUT "the left ones released", '@keys AA 9D B8'
    BIOS_FLAGS "BIOS"
    INPUT "and released", '@keys B6 E09D E0B8'
    BIOS_FLAGS "BIOS"
    INPUT "Caps Lock and Scroll Lock again", '@keys 3A BA 46 C6'
    BIOS_FLAGS "BIOS"

    INPUT "mouse right", '@mouse 5 0'
    INPUT "mouse left and up", '@mouse -7 -3'
    INPUT "mouse down", '@mouse 0 9'
    INPUT "left button", '@buttons 1'
    INPUT "moved with it", '@mouse 2 2'
    INPUT "and the right one", '@buttons 3'
    INPUT "only the right one", '@buttons 2'
    INPUT "none", '@buttons 0'

    keyboard Disable
    mouse Disable
    note "end"
    mov ax, 0x4c00
    int 0x21

; Writes the text at DS:DX to COM1, or to C:\INPUT.TXT when the BIOS data say
; that there is no such port.
ask:
    mov di, dx
    push ds
    pop es
    mov cx, -1
    xor al, al
    cld
    repne scasb
    not cx
    dec cx
    push cx
    push dx
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    cmp word [es:0], 0
    je .no_port
    TEXT 'COM1'
    mov dx, last_text
    mov ax, 0x3d01
    int 0x21
    jnc .opened
.no_port:
    TEXT 'C:\INPUT.TXT'
    mov dx, last_text
    mov ax, 0x3d01
    int 0x21
    jnc .append
    xor cx, cx
    mov ah, 0x3c
    int 0x21
.append:
    mov bx, ax
    xor cx, cx
    xor dx, dx
    mov ax, 0x4202
    int 0x21
    mov ax, bx
.opened:
    mov bx, ax
    pop dx
    pop cx
    mov ah, 0x40
    int 0x21
    mov ah, 0x3e
    int 0x21
    ret

log_events:                     ; waits for the end of F11
    mov si, events
.next:
    mov ax, si
    sub ax, events
    shr ax, 4
.wait:
    cmp [count], ax
    jbe .wait
    cmp byte [si + 2], 0x7a     ; AL: F11
    jne .show
    cmp byte [si + 3], 0        ; AH: pressed
    je .skip
    mov word [count], 0
    ret
.show:
    mov al, [left_out]
    test al, al
    jz .all
    cmp [si + 2], al
    je .skip
.all:
    cmp word [si], 'K'
    jne .mouse
    log " key: AX", word [si + 2]
    log "  BX", word [si + 4]    ; the others are left over from anything
    jmp .skip
.mouse:
    log " mouse: AX", word [si + 2]
    log "  BX", word [si + 4]
    log "  CX", word [si + 6]
    log "  DX", word [si + 8]
    log "  SI", word [si + 10]
    log "  DI", word [si + 12]
.skip:
    add si, EVENT_SIZE
    jmp .next

%macro REMEMBER 1               ; a letter
    push ds
    push bp
    push ax
    MOV_SEGMENT ax, 2
    mov ds, ax
    pop ax
    push bx
    mov bx, [count]
    cmp bx, MOST_EVENTS
    jae %%full
    shl bx, 4
    mov word [events + bx], %1
    mov [events + bx + 2], ax
    mov [events + bx + 6], cx
    mov [events + bx + 8], dx
    mov [events + bx + 10], si
    mov [events + bx + 12], di
    mov cx, bx
    pop bx
    push bx
    xchg cx, bx
    mov [events + bx + 4], cx
    inc word [count]
%%full:
    pop bx
%endmacro

key_event:
    REMEMBER 'K'
    cmp byte [keep_state], 0
    je .done
    push bx
    mov bl, al
    mov bh, 0
    test ah, ah
    js .released
    test byte [state + bx], 0x80
    jnz .held
    xor byte [state + bx], 1
.held:
    or byte [state + bx], 0x80
    jmp .kept
.released:
    and byte [state + bx], 0x7f
.kept:
    pop bx
.done:
    pop bp
    pop ds
    retf

mouse_event:
    REMEMBER 'M'
    pop bp
    pop ds
    retf

SEGMENT_AGAIN 2
code: dw 0
count: dw 0
keep_state: db 0
left_out: db 0
characters: dd 0
information: times 16 db 0xee
state: times 256 db 0
events: times MOST_EVENTS * EVENT_SIZE db 0
MODULE_END
