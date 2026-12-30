; SPDX-License-Identifier: GPL-2.0-or-later
; INT 31h, the services of the DPMI host, as programs call them themselves:
; selectors, memory, vectors, and interrupts in real mode. The program `exceptn`
; has the functions for faults. Not here: an unknown function and 0B11h, which
; crash the original's DOS extender; 0000h for no selector, and 0503h, another
; size for a block, which never return there; and descriptors of ring 0, which
; the original accepts.
%define MODULE 'DPMI'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro DPMI 2                   ; title, function: logs whether it failed, and with what
    mov ax, %2
    int 0x31
    call keep
    log %1, word [failed]
%endmacro
%macro ERROR 0                  ; AX of a call that failed, if it is no longer the function
    log "  AX", word [kept]
%endmacro
%macro PAIR 3                   ; two registers from a double word: high, low, value
    mov %1, word [%3 + 2]
    mov %2, word [%3]
%endmacro
; Without the bit that says whether the segment was used: Linux always sets it.
%macro RIGHTS 2                 ; title, selector
    mov si, %2
    xor eax, eax
    lar ax, si
    setz bl
    mov bh, 0
    log %1, bx
    and ah, 0xfe
    log "  rights", ax
    xor eax, eax
    lsl eax, si
    push eax
    pop word [limit]
    pop word [limit + 2]
    logd "  limit", word [limit + 2], word [limit]
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel GlobalFix, ds        ; its address is used below

    note "the host"
    DPMI "0400: failed", 0x0400
    log " version", word [kept]
    log " flags", word [kept + 2]
    mov ax, [kept + 4]
    mov ah, 0
    log " processor", ax
    log " interrupt controllers", word [kept + 6]
    DPMI "0003: failed", 0x0003
    log " from one selector to the next", word [kept]
    mov bx, 0x2222
    mov cx, 0x3333
    DPMI "0604, the size of a page: failed", 0x0604
    ERROR
    log "  BX", word [kept + 2]
    log "  CX", word [kept + 4]

    note "selectors"
    mov cx, 1
    DPMI "0000, one: failed", 0x0000
    mov ax, [kept]
    mov [selector], ax
    and ax, 7
    log " its low bits", ax
    RIGHTS " can be used", word [selector]
    mov bx, [selector]
    push ds
    pop es
    mov di, descriptor
    DPMI "0006, its base: failed", 0x0006
    log " base, high", word [kept + 4]
    log " base, low", word [kept + 6]
    mov bx, ds
    DPMI "0006 of the data segment: failed", 0x0006
    mov ax, [kept + 6]
    mov [base], ax
    mov ax, [kept + 4]
    mov [base + 2], ax
    mov bx, [selector]
    PAIR cx, dx, base
    DPMI "0007, the base of the data segment: failed", 0x0007
    mov bx, [selector]
    xor cx, cx
    mov dx, 0x1f
    DPMI "0008, a limit of 1Fh: failed", 0x0008
    RIGHTS " can be used", word [selector]
    mov word [mark], 0x1234
    mov bx, [selector]
    PAIR cx, dx, base
    add dx, mark
    adc cx, 0
    DPMI "0007, at a word: failed", 0x0007
    mov es, [selector]
    log " the word there", word [es:0]
    push word 0
    pop es
    mov bx, [selector]
    xor cx, cx
    xor dx, dx
    DPMI "0007, at 0: failed", 0x0007
    mov bx, [selector]
    mov cx, 0xffff
    mov dx, cx
    DPMI "0008, 4 GB: failed", 0x0008
    mov es, [selector]
    mov eax, [base]
    log " the word, by its address", word [es:eax + mark]
    push word 0
    pop es
    mov bx, [selector]
    mov cx, 0x10
    mov dx, 1
    DPMI "0008, more than 1 MB, not a whole page: failed", 0x0008
    ERROR
    mov bx, [selector]
    mov cx, 0x1f
    mov dx, 0xffff
    DPMI "0008, 2 MB: failed", 0x0008
    RIGHTS " can be used", word [selector]
%macro SET_RIGHTS 2             ; title, rights
    mov bx, [selector]
    mov cx, %2
    DPMI %strcat("0009, ", %1, ": failed"), 0x0009
    ERROR
    RIGHTS " can be used", word [selector]
%endmacro
    SET_RIGHTS "code", 0x00fb
    SET_RIGHTS "data that cannot be written", 0x00f1
    SET_RIGHTS "not present", 0x0073
    SET_RIGHTS "data", 0x00f3

    note "descriptors"
    mov bx, ds
    push ds
    pop es
    mov di, descriptor
    DPMI "000B of the data segment: failed", 0x000b
    logm " its rights", ds, descriptor + 5, 2
    mov ax, [descriptor + 2]
    sub ax, [base]
    log " base less that of 0006", ax
    mov bx, [selector]
    mov di, descriptor
    DPMI "000C, the same for ours: failed", 0x000c
    mov es, [selector]
    log " the word, through it", word [es:mark]
    mov bx, cs
    DPMI "000A, code as data: failed", 0x000a
    mov ax, [kept]
    mov [alias], ax
    RIGHTS " can be used", word [alias]
    mov es, [alias]
    mov ax, [es:start]
    sub ax, [cs:start]
    log " the first word of the code less that word", ax
    push ds
    pop es
    mov bx, [alias]
    DPMI "0001, free: failed", 0x0001
    RIGHTS " can be used", word [alias]
    mov bx, [alias]
    DPMI "0001 again: failed", 0x0001
    ERROR
    mov cx, 3
    DPMI "0000, three: failed", 0x0000
    mov ax, [kept]
    mov [alias], ax
    add ax, 16
    mov [third], ax
    RIGHTS " the third can be used", word [third]
    mov bx, [third]
    DPMI "0001, the third: failed", 0x0001
    mov bx, [alias]
    DPMI "0001, the first: failed", 0x0001
    mov ax, [alias]
    add ax, 8
    mov [third], ax
    RIGHTS " the second can be used", word [third]
    mov bx, [third]
    DPMI "0001, the second: failed", 0x0001
    mov bx, 0x40
    DPMI "0002, the segment 40h: failed", 0x0002
    mov ax, [kept]
    mov [third], ax
    mov bx, 0x40
    DPMI " again: failed", 0x0002
    mov ax, [kept]
    sub ax, [third]
    log " less the first time", ax
    RIGHTS " can be used", word [third]

    note "memory"
    push ds
    pop es
    mov di, information
    DPMI "0500: failed", 0x0500
    cmp dword [information], 0x10000
    setae al
    mov ah, 0
    log " at least 64 KB", ax
    xor bx, bx                  ; which of the 12 numbers are FFFFFFFFh
    mov cx, 12
    mov si, information + 44
.number:
    shl bx, 1
    cmp dword [si], -1
    jne .known
    inc bx
.known:
    sub si, 4
    loop .number
    log " unknown", bx
    mov bx, 1
    xor cx, cx
    DPMI "0501, 64 KB: failed", 0x0501
    mov ax, [kept + 4]          ; CX, then BX: the address
    mov [address], ax
    mov ax, [kept + 2]
    mov [address + 2], ax
    mov ax, [kept + 10]         ; DI, then SI: the handle
    mov [handle], ax
    mov ax, [kept + 8]
    mov [handle + 2], ax
    mov bx, [selector]
    PAIR cx, dx, address
    DPMI "0007, there: failed", 0x0007
    mov bx, [selector]
    xor cx, cx
    mov dx, 0xffff
    DPMI "0008, all of it: failed", 0x0008
    mov es, [selector]
    mov word [es:0], 0x4321
    mov word [es:0xfffe], 0x8765
    mov bx, [selector]
    PAIR cx, dx, address
    DPMI "0007, there: failed", 0x0007
    mov es, [selector]
    log " the first word", word [es:0]
    log " the last of the 64 KB", word [es:0xfffe]
    push ds
    pop es
    PAIR bx, cx, address
    xor si, si
    mov di, 0x1000
    DPMI "0600, lock: failed", 0x0600
    ERROR
    PAIR bx, cx, address
    xor si, si
    mov di, 0x1000
    DPMI "0601, unlock: failed", 0x0601
    ERROR
    PAIR si, di, handle
    DPMI "0502, free: failed", 0x0502
    PAIR si, di, handle
    DPMI "0502 again: failed", 0x0502
    ERROR
    mov bx, 0x7fff
    mov cx, 0xffff
    DPMI "0501, 2 GB: failed", 0x0501
    ERROR
    xor bx, bx
    xor cx, cx
    DPMI "0501, nothing: failed", 0x0501
    ERROR
    mov bx, [selector]
    DPMI "0001: failed", 0x0001

    note "vectors"
    mov bl, 0x60
    DPMI "0204, of INT 60h: failed", 0x0204
    mov ax, [kept + 4]
    mov [old + 2], ax
    mov ax, [kept + 6]
    mov [old], ax
    mov bl, 0x60
    mov cx, cs
    mov dx, on_interrupt
    DPMI "0205, ours: failed", 0x0205
    int 0x60
    log " calls of INT 60h", word [count]
    push es
    mov ax, 0x3560
    int 0x21
    mov ax, es
    pop es
    mov cx, cs
    sub ax, cx
    log "INT 21h 35h, segment less ours", ax
    sub bx, on_interrupt
    log " offset less ours", bx
    mov bl, 0x60
    PAIR cx, dx, old
    DPMI "0205, the old one: failed", 0x0205
    mov bl, 0x60
    DPMI "0200, in real mode: failed", 0x0200
    mov bl, 0x60
    mov cx, 0x1234
    mov dx, 0x5678
    DPMI "0201: failed", 0x0201
    mov bl, 0x60
    DPMI "0200: failed", 0x0200
    log " segment", word [kept + 4]
    log " offset", word [kept + 6]
    mov bl, 0x60
    xor cx, cx
    xor dx, dx
    DPMI "0201, none: failed", 0x0201
    mov ax, 0x0900              ; interrupts off
    int 0x31
    mov [state], al
    mov ax, 0x0902              ; are they on?
    int 0x31
    mov [state + 1], al
    mov ax, 0x0901              ; on
    int 0x31
    mov [state + 2], al
    mov ax, 0x0902
    int 0x31
    mov [state + 3], al
    logm "0900, 0902, 0901, 0902: AL", ds, state, 4

    note "interrupts in real mode"
    push ds
    pop es
%macro REAL 3                   ; title, interrupt, AX: logs AX, BX and the flags
    mov word [real + 0x1c], %3
    mov word [real + 0x10], 0
    mov di, real
    mov bx, %2
    xor cx, cx
    DPMI %1, 0x0300
    log "  AX", word [real + 0x1c]
    log "  BX", word [real + 0x10]
    mov ax, [real + 0x20]
    and ax, 1
    log "  carry", ax
%endmacro
    REAL "0300, INT 2Fh 1500h, CD-ROM: failed", 0x2f, 0x1500
    REAL "0300, INT 21h 19h, the drive: failed", 0x21, 0x1900
    REAL "0300, INT 33h, a mouse: failed", 0x33, 0
    REAL "0300, INT 16h 01h, a key: failed", 0x16, 0x0100

    note "INT 2Fh"
    mov ax, 0x1686
    int 0x2f
    log "1686, in protected mode: AX", ax
    mov ax, 0x1687
    int 0x2f
    log "1687, the host: AX", ax
    note "end"
    mov ax, 0x4c00
    int 0x21

; The registers after a call, in the order AX, BX, CX, DX, SI, DI; and carry
keep:
    mov [kept], ax
    mov [kept + 2], bx
    mov [kept + 4], cx
    mov [kept + 6], dx
    mov [kept + 8], si
    mov [kept + 10], di
    setc byte [failed]
    ret

on_interrupt:
    push ds
    push ax
    MOV_SEGMENT ax, 2
    mov ds, ax
    inc word [count]
    pop ax
    pop ds
    iret

SEGMENT_AGAIN 2
failed: dw 0
kept: times 6 dw 0
limit: dd 0
base: dd 0
address: dd 0
handle: dd 0
old: dd 0
selector: dw 0
alias: dw 0
third: dw 0
mark: dw 0
count: dw 0
state: times 4 db 0
descriptor: times 8 db 0
information: times 48 db 0
real: times 50 db 0
MODULE_END
