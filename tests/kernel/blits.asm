; SPDX-License-Identifier: GPL-2.0-or-later
; The display driver's BitBlt: all 256 raster operations, places that are not
; at the start of a byte, monochrome to colour and back, a bitmap's bits
; moved within it, and more than the source has.
%define MODULE 'BLITS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "display.inc"

%define SRCCOPY 0x00cc, 0x0020
%define SRCINVERT 0x0066, 0x0046
%define SRCAND 0x0088, 0x00c6
%define SRCPAINT 0x00ee, 0x0086
%define WHITENESS 0x00ff, 0x0062

%macro NEW_BITMAP 3-4           ; PBITMAP, width, height; mono or colour
    mov di, %1
    mov ax, %2
    mov bx, %3
    mov dx, 0x0101
    call %4
%endmacro

; BLT to, x, y, from, x, y, width, height, operation (two words)
; All registers survive.
%macro BLT 10
    pusha
    display BitBlt, ds, word %1, %2, %3, ds, word %4, %5, %6, %7, %8, %9, %10, 0, 0, ds, word draw_mode
    popa
%endmacro

; In the bitmap DS:DI, the first 8 pixels of line CX from the bits of AL
%macro SET_LINE 1
    mov al, %1
    call set_line
%endmacro
set_line:
    pusha
    xor bx, bx
.next:
    add al, al
    push ax
    sbb eax, eax
    and eax, 0xffffff
    call set_pixel
    pop ax
    inc bx
    cmp bx, 8
    jb .next
    popa
    ret
get_line:                       ; and back, in AL
    push bx
    push dx
    xor bx, bx
    mov dl, 0
.next:
    add dl, dl
    call pixel_letter
    cmp al, '.'
    je .black
    inc dx
.black:
    inc bx
    cmp bx, 8
    jb .next
    mov al, dl
    pop dx
    pop bx
    ret

; All raster operations between the bitmaps `target` and `source` with a brush: each
; result has the number of its operation, as the bits stand.
all_operations:
    xor si, si
.next:
    mov di, [target]
    mov cx, 1
    SET_LINE 0xaa
    display BitBlt, ds, di, 0, 1, ds, word [source], 0, 2, 8, 1, si, 0, ds, word brush, ds, word draw_mode
    mov cx, 1
    call get_line
    mov bx, si
    and bx, 15
    mov [results + bx], al
    cmp bx, 15
    jne .go_on
    logm "  ", ds, word results, 16
.go_on:
    inc si
    cmp si, 256
    jb .next
    ret

start:
    kernel InitTask
    kernel WaitEvent, 0
    call display_setup
    mov [log_brush + 4], ds

    note "all operations, monochrome"
    NEW_BITMAP mono1, 8, 4, make_bitmap
    NEW_BITMAP mono2, 8, 4, make_bitmap
    mov cx, 2
    SET_LINE 0xcc
    mov di, mono_bitmap         ; a pattern
    xor cx, cx
.pattern:
    SET_LINE 0xf0
    inc cx
    cmp cx, 8
    jb .pattern
    mov di, mono1
    SET_COLORS WHITE, BLACK
    display RealizeObject, ds, di, 2, ds, word log_brush, ds, word brush, 0, 0
    mov word [target], mono1
    mov word [source], mono2
    call all_operations
    note "in colour"
    NEW_BITMAP color1, 8, 4, make_color_bitmap
    NEW_BITMAP color2, 8, 4, make_color_bitmap
    mov cx, 2
    SET_LINE 0xcc
    mov di, color1
    SET_COLORS WHITE, BLACK
    display RealizeObject, ds, di, 2, ds, word log_brush, ds, word brush, 0, 0
    mov word [target], color1
    mov word [source], color2
    call all_operations
    note "from monochrome to colour"
    mov word [source], mono2
    call all_operations
    note "from colour to monochrome"
    mov di, mono1
    SET_COLORS WHITE, BLACK
    display RealizeObject, ds, di, 2, ds, word log_brush, ds, word brush, 0, 0
    mov word [target], mono1
    mov word [source], color2
    call all_operations

    note "from any place to any other"
    NEW_BITMAP mono3, 60, 3, make_bitmap
    mov ax, 1
    call fill_noise
    call show_bits
    NEW_BITMAP mono4, 60, 3, make_bitmap
    mov si, places
.place:
    mov di, mono4
    mov ax, 77
    call fill_noise
    lodsw
    mov bx, ax
    lodsw
    mov cx, ax
    lodsw
    mov dx, ax
    BLT mono4, bx, 1, mono3, cx, 0, dx, 2, SRCCOPY
    BLT mono4, bx, 0, mono3, cx, 2, dx, 1, SRCINVERT
    call show_bits
    cmp si, places_end
    jb .place

    note "colours from a monochrome bitmap"
    NEW_BITMAP color3, 40, 3, make_color_bitmap
    SET_COLORS 0x0000ff, 0x00ff00
    BLT color3, 3, 0, mono3, 5, 0, 33, 2, SRCCOPY
    call show_picture
    note " and with what was there"
    SET_COLORS WHITE, BLACK
    BLT color3, 1, 0, mono3, 0, 1, 20, 2, SRCAND
    BLT color3, 21, 0, mono3, 0, 1, 18, 2, SRCPAINT
    call show_picture

    note "black and white from a colour bitmap"
    mov di, color4
    mov ax, 32
    mov bx, 4
    call make_color_bitmap
    xor cx, cx
.color_line:
    xor bx, bx
.color:
    mov si, bx
    add si, cx
    and si, 15
    shl si, 2
    mov eax, [known_colors + si]
    call set_pixel
    inc bx
    cmp bx, 32
    jb .color
    inc cx
    cmp cx, 4
    jb .color_line
    call show_picture
    NEW_BITMAP mono5, 32, 4, make_bitmap
    xor si, si
.background:
    mov di, mono5
    mov al, 0x55
    call fill_bits
    mov eax, [known_colors + si]
    mov [draw_mode + 24], eax
    mov dword [draw_mode + 28], 0
    call set_colors
    BLT mono5, 1, 0, color4, 0, 0, 30, 4, SRCCOPY
    call show_bits
    add si, 4
    cmp si, 64
    jb .background

    note "colours from place to place"
    NEW_BITMAP color5, 32, 4, make_color_bitmap
    SET_COLORS WHITE, BLACK
    BLT color5, 5, 1, color4, 2, 0, 21, 3, SRCCOPY
    call show_picture
    BLT color5, 0, 0, color4, 7, 3, 32, 1, SRCCOPY
    call show_picture

    note "moved within the bitmap"
    xor si, si
.move:
    mov di, color6
    mov ax, 24
    mov bx, 6
    call make_color_bitmap
    BLT color6, 0, 0, color4, 0, 0, 24, 4, SRCCOPY
    BLT color6, 0, 4, color4, 5, 0, 24, 2, SRCCOPY
    BLT color6, word [moves + si], word [moves + si + 2], color6, 4, 2, 13, 3, SRCCOPY
    call show_picture
    call free_bitmap
    note " "
    mov di, mono6
    mov ax, 24
    mov bx, 6
    mov dx, 0x0101
    call make_bitmap
    mov ax, 5
    call fill_noise
    BLT mono6, word [moves + si], word [moves + si + 2], mono6, 4, 2, 13, 3, SRCCOPY
    call show_bits
    call free_bitmap
    note " "
    add si, 4
    cmp si, moves_end - moves
    jb .move

    note "only what the source has"
    xor si, si
.beyond:
    mov di, color7
    mov ax, 24
    mov bx, 6
    call make_color_bitmap
    BLT color7, 0, 0, color4, 0, 0, 24, 6, WHITENESS
    BLT color7, 2, 1, color4, word [beyond + si], word [beyond + si + 2], word [beyond + si + 4], 4, SRCCOPY
    call show_picture
    call free_bitmap
    note " "
    mov di, mono7
    mov ax, 24
    mov bx, 6
    mov dx, 0x0101
    call make_bitmap
    BLT mono7, 0, 0, mono5, 0, 0, 24, 6, WHITENESS
    BLT mono7, 2, 1, mono5, word [beyond + si], word [beyond + si + 2], word [beyond + si + 4], 4, SRCCOPY
    call show_bits
    call free_bitmap
    note " "
    add si, 6
    cmp si, beyond_end - beyond
    jb .beyond
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
target: dw 0
source: dw 0
results: times 16 db 0
log_brush:
    dw 3
    dw mono_bitmap, 0
    dw 0, 0, 0, 0
places:                         ; to, from, width
    dw 0, 0, 60, 1, 0, 59, 0, 1, 59, 3, 3, 3, 3, 9, 4, 8, 11, 16, 13, 6, 33, 7, 22, 1, 17, 16, 15, 5, 13, 43
places_end:
moves:
    dw 4, 1, 4, 3, 3, 2, 5, 2, 0, 0, 9, 3, 0, 3, 9, 0, 4, 2
moves_end:
beyond:                         ; from, width, in a bitmap of 32 x 4: left, right, above, below, all but a pixel, outside
    dw -3, 0, 20, 25, 0, 20, 4, -2, 20, 4, 2, 20, 31, 3, 20, 40, 0, 20, 0, 5, 20, -30, 0, 20
beyond_end:
%macro BITMAPS 1-*
    %rep %0
        %1: times BM_SIZE db 0
        %rotate 1
    %endrep
%endmacro
    BITMAPS mono1, mono2, mono3, mono4, mono5, mono6, mono7, color1, color2, color3, color4, color5, color6, color7
brush: times 600 db 0
MODULE_END
