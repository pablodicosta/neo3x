; SPDX-License-Identifier: GPL-2.0-or-later
; StretchBlt with COLORONCOLOR: which column and row of the bitmap each pixel comes
; from. The columns are numbered: for each bit of the number there is a pass, in
; which those that have it are white.
%define MODULE 'SCALED'
%define HEAP_SIZE 0x1000
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
SRCCOPY equ 0x00cc0020
MOST equ 200                    ; columns and rows of the bitmap
BITS_NEEDED equ 8

; COLUMNS from, how many, to how many; negative: mirrored
%macro COLUMNS 3
    log %strcat("columns from ", %1, ", ", %2, " to"), word %3
    mov word [from], %1
    mov word [size], %2
    mov word [wanted], %3
    mov byte [down], 0
    call measure
%endmacro
%macro ROWS 3
    log %strcat("rows from ", %1, ", ", %2, " to"), word %3
    mov word [from], %1
    mov word [size], %2
    mov word [wanted], %3
    mov byte [down], 1
    call measure
%endmacro

measure:
    push ds
    pop es
    cld
    mov di, numbers
    mov cx, MOST
    xor al, al
    rep stosb
    mov ax, [wanted]            ; without its sign
    cwd
    xor ax, dx
    sub ax, dx
    mov [count], ax
    mov word [bit], 0
.pass:
    call draw_numbers
    mov bx, 100                 ; a mirrored one goes to the left of its place
    cmp word [wanted], 0
    jge .place
    add bx, [count]
    dec bx
.place:
    mov [place], bx
    cmp byte [down], 0
    jne .rows
    gdi StretchBlt, [dc], [place], 50, [wanted], 1, [memory], [from], 0, [size], 1, dword SRCCOPY
    jmp .read
.rows:
    gdi StretchBlt, [dc], 50, [place], 1, [wanted], [memory], 0, [from], 1, [size], dword SRCCOPY
.read:
    xor si, si
.pixel:
    mov bx, si
    add bx, 100
    cmp byte [down], 0
    jne .lower
    gdi GetPixel, [dc], bx, 50
    jmp .seen
.lower:
    gdi GetPixel, [dc], 50, bx
.seen:
    test ax, ax
    jz .black
    mov cx, [bit]
    mov al, 1
    shl al, cl
    or [numbers + si], al
.black:
    inc si
    cmp si, [count]
    jb .pixel
    inc word [bit]
    cmp word [bit], BITS_NEEDED
    jb .pass
    xor si, si
.line:                          ; 32 in a line of the log
    mov cx, [count]
    sub cx, si
    cmp cx, 32
    jbe .last
    mov cx, 32
.last:
    lea bx, [numbers + si]
    logm " ", ds, bx, cx
    add si, 32
    cmp si, [count]
    jb .line
    ret

; White where the column's (or row's) number has the bit
draw_numbers:
    xor si, si
.next:
    mov ax, si
    mov cx, [bit]
    shr ax, cl
    and ax, 1
    neg ax
    cwd
    and dx, 0x00ff
    cmp byte [down], 0
    jne .row
    gdi SetPixel, [memory], si, 0, dx, ax
    jmp .done
.row:
    gdi SetPixel, [memory], 0, si, dx, ax
.done:
    inc si
    cmp si, MOST
    jb .next
    ret

start:
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, di
    user GetDC, 0
    mov [dc], ax
    gdi SetStretchBltMode, ax, 3 ; COLORONCOLOR
    gdi CreateCompatibleDC, [dc]
    mov [memory], ax
    gdi CreateCompatibleBitmap, [dc], MOST, MOST
    gdi SelectObject, [memory], ax

    COLUMNS 0, 4, 10
    COLUMNS 0, 16, 24
    COLUMNS 0, 7, 100
    COLUMNS 0, 33, 100
    COLUMNS 5, 16, 40
    COLUMNS 0, 10, 4
    COLUMNS 0, 40, 16
    COLUMNS 0, 100, 33
    COLUMNS 0, 200, 50
    COLUMNS 7, 150, 61
    COLUMNS 0, 5, 5
    COLUMNS 0, 1, 9
    COLUMNS 0, 16, -24
    COLUMNS 0, 40, -16
    COLUMNS 0, 16, -16
    ROWS 0, 4, 10
    ROWS 0, 33, 100
    ROWS 0, 100, 33
    ROWS 7, 150, 61
    ROWS 0, 16, -24
    ROWS 0, 40, -16
    note "end"
    user ExitWindows, dword 0, 0

SEGMENT_AGAIN 2
dc: dw 0
memory: dw 0
from: dw 0
size: dw 0
wanted: dw 0
count: dw 0
place: dw 0
bit: dw 0
down: db 0
numbers: times MOST db 0
MODULE_END
