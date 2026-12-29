; SPDX-License-Identifier: GPL-2.0-or-later
; The display driver's functions for device-independent bitmaps: all formats, into
; a bitmap and out of it, in parts, and compressed. (GDIDRAW, on GDI, has the rest.)
%define MODULE 'DIBS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "display.inc"

BI_RGB equ 0
BI_RLE4 equ 2
INFO_WIDTH equ 4
INFO_HEIGHT equ 8
INFO_BIT_COUNT equ 14
INFO_COMPRESSION equ 16
INFO_SIZE equ 20
COLOR_TABLE equ 40

; HEADER width, height, bits a pixel, compression
%macro HEADER 4
    mov dword [info + INFO_WIDTH], %1
    mov dword [info + INFO_HEIGHT], %2
    mov word [info + INFO_BIT_COUNT], %3
    mov dword [info + INFO_COMPRESSION], %4
    mov dword [info + INFO_SIZE], 0
%endmacro

; BITS set or get, first line, lines, the bits: with the bitmap DS:DI
%macro BITS_OF 4
    display DeviceBitmapBits, ds, di, %1, %2, %3, ds, word %4, ds, word info, ds, word draw_mode, 0, 0
%endmacro
%macro CLEAR 0
    mov al, 0
    call fill_bits
%endmacro

vga_colors:                     ; the 16 colours in the table, as blue, green, red
    pusha
    push ds
    pop es
    mov si, known_colors
    mov di, info + COLOR_TABLE
    mov cx, 16
.next:
    mov al, [si + 2]
    mov ah, [si + 1]
    stosw
    movzx ax, byte [si]
    stosw
    add si, 4
    loop .next
    popa
    ret

get_buffer:                     ; fills it with 0xee
    pusha
    push ds
    pop es
    mov di, buffer
    mov cx, 400
    mov ax, 0xeeee
    rep stosw
    popa
    ret

start:
    kernel InitTask
    kernel WaitEvent, 0
    call display_setup
    SET_COLORS WHITE, BLACK
    mov di, color1
    mov ax, 19
    mov bx, 5
    call make_color_bitmap
    mov di, mono1
    mov ax, 19
    mov bx, 5
    mov dx, 0x0101
    call make_bitmap
    call vga_colors

%macro SET_EACH 3               ; name, bits a pixel, the bits
    note %1
    HEADER 19, 5, %2, BI_RGB
    mov di, color1
    CLEAR
    BITS_OF 0, 0, 5, %3
    log " lines", ax
    call show_picture
    note " "
    mov di, mono1
    CLEAR
    BITS_OF 0, 0, 5, %3
    log " lines", ax
    call show_bits
%endmacro
    SET_EACH "1 bit a pixel", 1, bits1
    mov dword [info + COLOR_TABLE], 0x00ff0000  ; red and yellow
    mov dword [info + COLOR_TABLE + 4], 0x00ffff00
    SET_EACH "with two colours", 1, bits1
    call vga_colors
    SET_EACH "4 bits a pixel", 4, bits4
    SET_EACH "8 bits a pixel", 8, bits8
    SET_EACH "24 bits a pixel", 24, bits24

    note "some lines of it"
    mov di, color1
    CLEAR
    HEADER 19, 5, 4, BI_RGB
    BITS_OF 0, 1, 2, bits4
    log " lines", ax
    call show_picture
    BITS_OF 0, 3, 5, bits4
    log " too many lines", ax
    call show_picture
    note " a larger one"
    CLEAR
    HEADER 24, 5, 4, BI_RGB
    BITS_OF 0, 0, 5, bits4
    log " lines", ax
    call show_picture

    note " a lower one"            ; with a higher one the original driver fails
    CLEAR
    HEADER 19, 3, 4, BI_RGB
    BITS_OF 0, 0, 3, bits4
    log " lines", ax
    call show_picture
    CLEAR
    BITS_OF 0, 1, 1, bits4
    log " its second line", ax
    call show_picture

    note "out of a bitmap"
    HEADER 19, 5, 24, BI_RGB
    BITS_OF 0, 0, 5, bits24
%macro GET_EACH 1               ; bits a pixel
    HEADER 19, 5, %1, BI_RGB
    mov cx, 64
    mov si, info + COLOR_TABLE
    call wipe_table
    call get_buffer
    BITS_OF 1, 1, 2, buffer
    log " lines", ax
    logm "  first", ds, word buffer, (19 * %1 + 31) / 32 * 4
    logm "  second", ds, word buffer + (19 * %1 + 31) / 32 * 4, (19 * %1 + 31) / 32 * 4
    logm "  behind it", ds, word buffer + (19 * %1 + 31) / 32 * 8, 4
%endmacro
    GET_EACH 24
    GET_EACH 4
    logm "  colours", ds, word info + COLOR_TABLE, 64
    GET_EACH 1
    logm "  colours", ds, word info + COLOR_TABLE, 8
    note " a monochrome one"
    mov di, mono1
    CLEAR
    BITS_OF 0, 0, 5, bits1
    GET_EACH 1
    logm "  colours", ds, word info + COLOR_TABLE, 8
    GET_EACH 4
    logm "  colours", ds, word info + COLOR_TABLE, 64
    GET_EACH 24
    note " through 8 bits and back"
    mov di, color1
    HEADER 19, 5, 8, BI_RGB
    BITS_OF 1, 0, 5, buffer
    log " lines", ax
    CLEAR
    BITS_OF 0, 0, 5, buffer
    call show_picture
    note " a lower one"
    HEADER 19, 5, 4, BI_RGB
    BITS_OF 0, 0, 5, bits4
%macro GET_HEIGHT 3             ; height, first line, lines
    HEADER 19, %1, 4, BI_RGB
    call get_buffer
    BITS_OF 1, %2, %3, buffer
    log " lines", ax
    logm "  first", ds, word buffer, 12
    logm "  second", ds, word buffer + 12, 12
%endmacro
    GET_HEIGHT 3, 0, 3
    GET_HEIGHT 3, 2, 3
    note " only the size"
    HEADER 19, 5, 4, BI_RGB
    display DeviceBitmapBits, ds, di, 1, 0, 5, 0, 0, ds, word info, ds, word draw_mode, 0, 0
    log " lines", ax
    logd " size", word [info + INFO_SIZE + 2], word [info + INFO_SIZE]
    call vga_colors

    note "compressed, 4 bits a pixel"
    CLEAR
    HEADER 19, 5, 4, BI_RLE4
    mov dword [info + INFO_SIZE], packed4_end - packed4
    BITS_OF 0, 0, 5, packed4
    log " lines", ax
    call show_picture

    note "end"
    mov ax, 0x4c00
    int 0x21

wipe_table:                     ; CX bytes at SI
    mov byte [si], 0x99
    inc si
    loop wipe_table
    ret

SEGMENT_AGAIN 2
info:
    dd 40, 0, 0
    dw 1, 0
    dd 0, 0, 0, 0, 0, 0
    times 1024 db 0
mono1: times BM_SIZE db 0
color1: times BM_SIZE db 0
; The lines from the bottom to the top. What is behind the 19 pixels is 0, because the
; original driver copies some of that too.
bits1:
    db 0xa5, 0x0f, 0x20, 0, 0x81, 0x55, 0xc0, 0, 0xff, 0x00, 0xe0, 0, 0x12, 0x34, 0x40, 0, 0x01, 0x80, 0x20, 0
bits4:
%assign line 0
%rep 5
    %assign x 0
    %rep 12
        %if x < 9
            db (((x + line) & 15) << 4) | ((x + line * 3 + 5) & 15)
        %elif x == 9
            db ((x + line) & 15) << 4
        %else
            db 0
        %endif
        %assign x x + 1
    %endrep
    %assign line line + 1
%endrep
bits8:
%assign line 0
%rep 5
    %assign x 0
    %rep 19
        db (x * 3 + line) & 15
        %assign x x + 1
    %endrep
    db 0
    %assign line line + 1
%endrep
bits24:
%assign line 0
%rep 5
    %assign x 0
    %rep 19
        %assign value (x * 5 + line) & 15
        %if value = 7
            db 0xc0, 0xc0, 0xc0
        %elif value = 8
            db 0x80, 0x80, 0x80
        %elif value > 8
            db ((value >> 2) & 1) * 255, ((value >> 1) & 1) * 255, (value & 1) * 255
        %else
            db ((value >> 2) & 1) * 128, ((value >> 1) & 1) * 128, (value & 1) * 128
        %endif
        %assign x x + 1
    %endrep
    db 0, 0, 0
    %assign line line + 1
%endrep
packed4:
    db 5, 0x9a, 0, 5, 0x12, 0x34, 0x50, 0, 4, 0xbb, 0, 0
    db 0, 2, 4, 1, 3, 0xc1, 0, 0
    db 0, 3, 0x12, 0x30, 16, 0xde, 0, 1
packed4_end:
buffer: times 800 db 0
MODULE_END
