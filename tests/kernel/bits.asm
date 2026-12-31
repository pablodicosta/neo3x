; SPDX-License-Identifier: GPL-2.0-or-later
; GDI's bitmaps in all depths on a screen with 256 colours: out of a bitmap, into
; one, and to the screen, with colours and with numbers of a palette, and with
; a program's own palette.
%define MODULE 'BITS'
%define HEAP_SIZE 0x1000
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "ask.inc"
%include "picture.inc"

%define GDI_GetBitmapBits 74
%define GDI_CreatePalette 360
%define GDI_SetDIBits 440
%define GDI_GetDIBits 441
%define USER_SelectPalette 282
%define USER_RealizePalette 283
RGB_COLORS equ 0
PALETTE_COLORS equ 1
PATCOPY equ 0x00f00021
SRCCOPY equ 0x00cc0020
W equ 16
H equ 4

%macro HEADER 1                 ; bits a pixel
    mov word [info + 14], %1
    mov dword [info + 16], 0
    mov dword [info + 20], 0
    mov dword [info + 32], 0
%endmacro
; GET_BITS bits a pixel, kind of colours, how many bytes of the table to show
%macro GET_BITS 3
    HEADER %1
    mov cx, 1024
    mov di, info + 40
    mov al, 0x99
    call fill
    mov cx, 256
    mov di, buffer
    mov al, 0xee
    call fill
    gdi GetDIBits, [dc], [bitmap], 0, H, ds, word buffer, ds, word info, %2
    log %strcat(" ", %1, " bits: lines"), ax
    logm "  bits", ds, word buffer, (W * %1 + 31) / 32 * 4 * H
%if %3
    logm "  colours", ds, word info + 40, %3
%endif
%if %1 == 8
    logm "  next", ds, word info + 40 + 64, 64
    logm "  the last", ds, word info + 40 + 1024 - 48, 48
    logm "  or words", ds, word info + 40 + 512 - 32, 32
%endif
    log "  used", word [info + 32]
%endmacro
%macro GET_ALL 1                ; kind of colours
    GET_BITS 1, %1, 8
    GET_BITS 4, %1, 64
    GET_BITS 8, %1, 64
    GET_BITS 24, %1, 0
%endmacro
; SET_BITS bits a pixel, kind of colours: the buffer and table are ready
%macro SET_BITS 2
    HEADER %1
    gdi SetDIBits, [dc], [target], 0, H, ds, word buffer, ds, word info, %2
    log %strcat(" ", %1, " bits: lines"), ax
    call show_target
%endmacro

fill:                           ; CX bytes at DI with AL
    push ds
    pop es
    cld
    rep stosb
    ret

show_target:                    ; its own bits: the numbers of its colours
    gdi GetBitmapBits, [target], dword W * H, ds, word raw
    logm "  numbers", ds, word raw, W * H
    ret

; A stripe of one pixel in the bitmap for each of 16 colours
stripes:
    xor si, si
.next:
    mov bx, si
    shl bx, 2
    gdi CreateSolidBrush, dword [colors + bx]
    mov [brush], ax
    gdi SelectObject, [memory], ax
    mov [old], ax
    gdi PatBlt, [memory], si, 0, 1, H, dword PATCOPY
    gdi SelectObject, [memory], [old]
    gdi DeleteObject, [brush]
    inc si
    cmp si, W
    jb .next
    gdi GetBitmapBits, [bitmap], dword W * H, ds, word raw
    logm " numbers", ds, word raw, W
    ret

; Something to set: numbers from 0 on in the buffer, and a table for them
numbers:
    push ds
    pop es
    mov di, buffer
    xor ax, ax
.next:
    stosb
    add al, 7
    cmp di, buffer + 256
    jb .next
    ret
rainbow:                        ; colours, as blue, green, red
    push ds
    pop es
    mov di, info + 40
    xor cx, cx
.next:
    mov al, cl
    stosb
    not al
    stosb
    mov al, cl
    shl al, 3
    stosb
    xor al, al
    stosb
    inc cx
    cmp cx, 256
    jb .next
    ret
places:                         ; numbers of a palette, from its end
    push ds
    pop es
    mov di, info + 40
    mov ax, 63
.next:
    stosw
    dec ax
    jns .same
    mov ax, 63
.same:
    cmp di, info + 40 + 512
    jb .next
    ret

everything:
    call stripes
    ; GetDIBits wants the bitmap in no device context
    gdi SelectObject, [memory], [before]
    note "out of the bitmap, colours"
    GET_ALL RGB_COLORS
    note "out of the bitmap, numbers"
    GET_ALL PALETTE_COLORS
    note "into a bitmap, colours"
    call numbers
    call rainbow
    SET_BITS 1, RGB_COLORS
    SET_BITS 4, RGB_COLORS
    SET_BITS 8, RGB_COLORS
    SET_BITS 24, RGB_COLORS
    note "into a bitmap, numbers"
    call places
    SET_BITS 1, PALETTE_COLORS
    SET_BITS 4, PALETTE_COLORS
    SET_BITS 8, PALETTE_COLORS
    gdi SelectObject, [memory], [bitmap]
    ret

start:
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, di
    START_CLOCK
    user ShowCursor, 0          ; an S3 card shows the pointer without the screen's memory
    user GetDC, 0
    mov [dc], ax
    gdi CreateCompatibleDC, ax
    mov [memory], ax
    gdi CreateCompatibleBitmap, [dc], W, H
    mov [bitmap], ax
    gdi CreateCompatibleBitmap, [dc], W, H
    mov [target], ax
    gdi SelectObject, [memory], [bitmap]
    mov [before], ax
    call everything

    note "=== with a palette of 64 colours"
    push ds
    pop es
    mov di, logical + 4
    xor cx, cx
.entry:
    mov al, cl
    shl al, 2
    stosb
    stosb
    mov al, 255
    sub al, cl
    stosb
    xor al, al
    stosb
    inc cx
    cmp cx, 64
    jb .entry
    gdi CreatePalette, ds, word logical
    mov [palette], ax
    user SelectPalette, [dc], ax, 0
    user RealizePalette, [dc]
    log "RealizePalette", ax
    user SelectPalette, [memory], [palette], 0
    user RealizePalette, [memory]
    log "in the bitmap", ax
    ; now half of the stripes are from it
    mov cx, 8
    mov di, colors
.numbered:
    mov ax, cx
    imul ax, 7
    mov [di], ax
    mov word [di + 2], 0x0100   ; PALETTEINDEX
    add di, 8
    loop .numbered
    call everything

    note "=== to the screen"
    gdi PatBlt, [dc], 0, 0, 640, 480, dword 0x00ff0062 ; white
    gdi StretchBlt, [dc], 10, 10, 320, 80, [memory], 0, 0, W, H, dword SRCCOPY
    gdi BitBlt, [dc], 340, 10, W, H, [memory], 0, 0, dword SRCCOPY
    call numbers
    call rainbow
    HEADER 8
    gdi SetDIBitsToDevice, [dc], 10, 100, W, H, 0, 0, 0, H, ds, word buffer, ds, word info, RGB_COLORS
    gdi StretchDIBits, [dc], 10, 110, 320, 80, 0, 0, W, H, ds, word buffer, ds, word info, RGB_COLORS, dword SRCCOPY
    HEADER 24
    gdi StretchDIBits, [dc], 10, 200, 320, 80, 0, 0, W, H, ds, word buffer, ds, word info, RGB_COLORS, dword SRCCOPY
    call places
    HEADER 8
    gdi SetDIBitsToDevice, [dc], 340, 100, W, H, 0, 0, 0, H, ds, word buffer, ds, word info, PALETTE_COLORS
    gdi StretchDIBits, [dc], 10, 290, 320, 80, 0, 0, W, H, ds, word buffer, ds, word info, PALETTE_COLORS, dword SRCCOPY
    ; and from the screen into the bitmap
    gdi BitBlt, [memory], 0, 0, W, H, [dc], 20, 300, dword SRCCOPY
    gdi GetBitmapBits, [bitmap], dword W * H, ds, word raw
    logm "from the screen", ds, word raw, W * H
    TAKE_PICTURE 'bits'
    note "end"
    user ExitWindows, dword 0, 0

SEGMENT_AGAIN 2
dc: dw 0
memory: dw 0
bitmap: dw 0
target: dw 0
before: dw 0
brush: dw 0
old: dw 0
palette: dw 0
colors: ; those that never change, and some that are mixed or nearest
    dd 0x000000, 0x0000ff, 0x00ff00, 0xff0000, 0xffffff, 0x808080, 0xc0c0c0, 0x800000
    dd 0xf0fbff, 0xa4a0a0, 0xc0dcc0, 0x008080, 0x102030, 0x405060, 0xa0b0d0, 0x00ffff
logical: dw 0x300, 64
    times 64 * 4 db 0
info: dd 40, W, H
    dw 1, 0
    dd 0, 0, 0, 0, 0, 0
    times 1024 db 0
raw: times 256 db 0
buffer: times 256 db 0
MODULE_END
