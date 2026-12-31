; SPDX-License-Identifier: GPL-2.0-or-later
; A display driver with 256 colours: the number of the colour that it takes for
; any other, and the dots that it mixes a brush of. Its bitmaps have a byte for
; each pixel, the number of its colour.
%define MODULE 'MIXED'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "display.inc"

start:
    kernel InitTask
    kernel WaitEvent, 0
    call display_setup
    mov di, color_bitmap

    note "the driver's own form of some colours"
%macro PHYSICAL 1
    display ColorInfo, ds, di, %1 >> 16, %1 & 0xffff, ds, word physical
    logd " its RGB", dx, ax
    logm "  its number", ds, word physical, 1
    display ColorInfo, ds, di, word [physical + 2], word [physical], 0, 0
    logd "  and back", dx, ax
%endmacro
    PHYSICAL 0x000000
    PHYSICAL 0x0000ff
    PHYSICAL 0xffffff
    PHYSICAL 0xc0dcc0           ; the four that Windows adds to a VGA's
    PHYSICAL 0xf0caa6
    PHYSICAL 0xf0fbff
    PHYSICAL 0xa4a0a0
    PHYSICAL 0x123456
    PHYSICAL 0xff000007         ; numbers of colours
    PHYSICAL 0xff0000fa

    note "the nearest of 512 colours: red grows fastest, blue is constant in 4 lines"
    xor si, si
.next:
    ; bits 0-2 of SI: red, 3-5: green, 6-8: blue
    mov ax, si
    call level
    mov [wanted], al
    mov ax, si
    shr ax, 3
    call level
    mov [wanted + 1], al
    mov ax, si
    shr ax, 6
    call level
    mov [wanted + 2], al
    display ColorInfo, ds, di, word [wanted + 2], word [wanted], ds, word physical
    mov al, [physical]
    mov bx, si
    and bx, 15
    mov [numbers + bx], al
    cmp bx, 15
    jne .more
    logm "  ", ds, word numbers, 16
.more:
    inc si
    cmp si, 512
    jb .next

    note "brushes"
    xor si, si
.brush:
    mov eax, [colors + si]
    call show_brush
    add si, 4
    cmp si, colors_end - colors
    jb .brush
    mov dword [random], 1
    mov cx, MORE
.random:
    imul eax, [random], 69069
    add eax, 12345
    and eax, 0xffffff
    mov [random], eax
    call show_brush
    loop .random
    note "end"
    mov ax, 0x4c00
    int 0x21

level:                          ; AL: 0 to 255 in seven steps, for the bits 0 to 2 of AX
    and ax, 7
    imul ax, 73
    shr ax, 1
    ret

show_brush:                     ; for the RGB in EAX: 8 lines of 8 numbers
    pushad
    mov [log_brush + 2], eax
    logd " colour", word [log_brush + 4], word [log_brush + 2]
    display RealizeObject, ds, di, 2, ds, word log_brush, ds, word brush, 0, 0
    display BitBlt, ds, di, 0, 0, 0, 0, 0, 0, 8, 8, 0x00f0, 0x0021, ds, word brush, ds, word draw_mode
    les bx, [di + BM_BITS]
    logm "  ", es, bx, 64
    popad
    ret

SEGMENT_AGAIN 2
%ifndef MORE
MORE equ 48
%endif
physical: dd 0
wanted: dd 0
numbers: times 16 db 0
random: dd 0
log_brush: dw 0
    dd 0
    dw 0
    dd 0
colors:                         ; greys, then ramps to a full colour, then others that Windows and programs use
    dd 0x000000, 0x101010, 0x202020, 0x303030, 0x404040, 0x505050, 0x606060, 0x707070, 0x808080, 0x909090
    dd 0xa0a0a0, 0xb0b0b0, 0xc0c0c0, 0xd0d0d0, 0xe0e0e0, 0xf0f0f0, 0xffffff
    dd 0x000020, 0x000040, 0x000060, 0x000080, 0x0000a0, 0x0000c0, 0x0000e0, 0x0000ff
    dd 0x002000, 0x004000, 0x008000, 0x00c000, 0x00ff00, 0x400000, 0x800000, 0xc00000, 0xff0000
    dd 0xe8ffff, 0xffe8e8, 0x80ffff, 0xff8080, 0x8080ff, 0xf0fbff, 0xc0dcc0, 0xf0caa6, 0xa4a0a0
colors_end:
brush: times 600 db 0
MODULE_END
