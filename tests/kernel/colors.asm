; SPDX-License-Identifier: GPL-2.0-or-later
; The display driver's colours and brushes: what a colour becomes on a
; monochrome bitmap, solid brushes there, hatches, patterns, and where a pattern
; starts.
%define MODULE 'COLORS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "display.inc"

PATCOPY_HIGH equ 0x00f0
PATCOPY_LOW equ 0x0021

; Realizes a brush for the bitmap DS:DI, with its origin at `origin`.
%macro BRUSH 3                  ; style, colour, hatch
    mov word [log_brush], %1
    mov dword [log_brush + 2], %2
    mov word [log_brush + 6], %3
    call realize_brush
%endmacro
realize_brush:
    pusha
    mov eax, [draw_mode + DM_BK_COLOR]
    mov [log_brush + 8], eax
    display RealizeObject, ds, di, 2, ds, word log_brush, 0, 0, word [origin + 2], word [origin]
    cmp ax, 600
    jbe .fits
    log "a brush has too many bytes", ax
.fits:
    display RealizeObject, ds, di, 2, ds, word log_brush, ds, word brush, word [origin + 2], word [origin]
    test ax, ax
    jnz .done
    note "no brush"
.done:
    popa
    ret

; Fills the bitmap DS:DI with the brush.
fill:
    pusha
    display BitBlt, ds, di, 0, 0, 0, 0, 0, 0, word [di + BM_WIDTH], word [di + BM_HEIGHT], PATCOPY_HIGH, PATCOPY_LOW, ds, word brush, ds, word draw_mode
    popa
    ret

show_mono:                      ; the bytes of the bitmap DS:DI, 8 lines of 8 pixels
    pusha
    les si, [di + BM_BITS]
    xor bx, bx
.line:
    es lodsw
    mov [mono_lines + bx], al
    inc bx
    cmp bx, 8
    jb .line
    logm "  ", ds, word mono_lines, 8
    popa
    ret

; How much of a colour has to be there for white: EAX the step of the ramp
ramp:
    pushad
    mov edx, eax
    xor eax, eax
    xor si, si                  ; the level
    xor bx, bx                  ; how many are white
    mov bp, 0xffff              ; the first of them
.next:
    push eax
    push edx
    push bx
    push si
    push bp
    mov edx, eax
    shr edx, 16
    mov di, mono_bitmap
    display ColorInfo, ds, di, dx, ax, ds, word physical
    pop bp
    pop si
    pop bx
    test ax, ax
    jz .black
    inc bx
    cmp bp, 0xffff
    jne .black
    mov bp, si
.black:
    pop edx
    pop eax
    add eax, edx
    inc si
    cmp si, 256
    jb .next
    log " white from", bp
    log " so many", bx
    popad
    ret

next_color:                     ; [random] gets another RGB
    push eax
    imul eax, [random], 69069
    add eax, 12345
    and eax, 0xffffff
    mov [random], eax
    pop eax
    ret

start:
    kernel InitTask
    kernel WaitEvent, 0
    call display_setup

    note "colours of a monochrome bitmap"
%macro RAMP 2
    note %1
    mov eax, %2
    call ramp
%endmacro
    RAMP "grey", 0x010101
    RAMP "red", 0x000001
    RAMP "green", 0x000100
    RAMP "blue", 0x010000
    RAMP "yellow", 0x000101
    RAMP "magenta", 0x010001
    RAMP "cyan", 0x010100
    mov di, mono_bitmap
    xor si, si
.known:
    display ColorInfo, ds, di, word [known_colors + si + 2], word [known_colors + si], ds, word physical
    logd " nearest", dx, ax
    push si
    mov eax, [known_colors + si]
    mov bx, 2
    mov cx, 3
    call set_pixel
    call pixel_letter
    mov ah, 0
    log "  drawn", ax
    pop si
    add si, 4
    cmp si, 64
    jb .known

    note " black or white, for 1024 colours"
    mov dword [random], 1
    mov cx, 32
.colors_line:
    push cx
    xor si, si
.colors_byte:
    mov cx, 8
.colors_bit:
    call next_color
    pusha
    display ColorInfo, ds, di, word [random + 2], word [random], ds, word physical
    test ax, ax
    popa
    jz .colors_black
    stc
.colors_black:
    rcl byte [random_bits + si], 1
    loop .colors_bit
    inc si
    cmp si, 4
    jb .colors_byte
    logm "  ", ds, word random_bits, 4
    pop cx
    loop .colors_line

    note "colours of a colour bitmap"
    mov di, color_bitmap
    xor si, si
.known2:
    display ColorInfo, ds, di, word [known_colors + si + 2], word [known_colors + si], ds, word physical
    logd " nearest", dx, ax
    add si, 4
    cmp si, 64
    jb .known2
    display ColorInfo, ds, di, 0x0200, 0x00ff, ds, word physical
    logd " with 02h in front", dx, ax

    note "solid brushes on a monochrome bitmap"
    mov di, mono_bitmap
    SET_COLORS WHITE, BLACK
    xor si, si
.solid:
    mov eax, [solid + si]
    logd " colour", word [solid + si + 2], word [solid + si]
    BRUSH 0, eax, 0
    call fill
    call show_mono
    add si, 4
    cmp si, solid_end - solid
    jb .solid

    note " and 64 more"
    mov dword [random], 1
    mov cx, 64
.solid_random:
    call next_color
    mov eax, [random]
    BRUSH 0, eax, 0
    call fill
    call show_mono
    loop .solid_random

    note "and on a colour bitmap"
    mov di, color_bitmap
    xor si, si
.solid2:
    mov eax, [known_colors + si]
    BRUSH 0, eax, 0
    call fill
    mov bx, 3
    mov cx, 4
    call pixel_letter
    mov [mono_lines], al
    mov bx, 7
    mov cx, 7
    call pixel_letter
    mov [mono_lines + 1], al
    mov byte [mono_lines + 2], 0
    logs " letters", ds, word mono_lines
    add si, 4
    cmp si, 64
    jb .solid2

    note "hatches on a monochrome bitmap"
    mov di, mono_bitmap
    xor si, si
.hatch:
    mov word [draw_mode + DM_BK_MODE], OPAQUE
    SET_COLORS WHITE, BLACK
    BRUSH 2, BLACK, si
    call fill
    call show_mono
    SET_COLORS BLACK, BLACK
    BRUSH 2, WHITE, si
    call fill
    call show_mono
    mov word [draw_mode + DM_BK_MODE], TRANSPARENT
    BRUSH 2, BLACK, si
    call fill
    call show_mono
    inc si
    cmp si, 6
    jb .hatch

    note "hatches on a colour bitmap"
    mov di, color_bitmap
    mov word [draw_mode + DM_BK_MODE], OPAQUE
    SET_COLORS 0xff0000, 0x00ff00
    BRUSH 2, 0x0000ff, 3
    call fill
    call show_picture
    note " other colours after it was realized"
    SET_COLORS 0x00ffff, 0xff00ff
    call fill
    call show_picture
    note " transparent, which has no effect here"
    BRUSH 2, WHITE, 0
    mov word [draw_mode + DM_BK_MODE], TRANSPARENT
    call fill
    call show_picture
    note " inverted where the hatch is"
    SET_COLORS WHITE, BLACK
    BRUSH 2, BLACK, 0
    call fill
    SET_COLORS BLACK, BLACK
    BRUSH 2, WHITE, 1
    display BitBlt, ds, di, 0, 0, 0, 0, 0, 0, 8, 8, 0x005a, 0x0049, ds, word brush, ds, word draw_mode
    call show_picture
    mov word [draw_mode + DM_BK_MODE], OPAQUE

    note "a monochrome pattern"
    mov di, mono_bitmap
    les bx, [di + BM_BITS]
    mov si, pattern
    mov cx, 8
.pattern:
    lodsb
    mov [es:bx], al
    add bx, 2
    loop .pattern
    mov di, target
    mov ax, 8
    mov bx, 8
    mov dx, 0x0101
    call make_bitmap
%macro PATTERN 3                ; its origin, the bitmap with it
    mov word [origin], %1
    mov word [origin + 2], %2
    mov eax, ds
    shl eax, 16
    mov ax, %3
    BRUSH 3, eax, 0
%endmacro
%macro ON_MONO 2                ; background, text
    SET_COLORS %1, %2
    call fill
    call show_mono
%endmacro
    PATTERN 0, 0, mono_bitmap
    ON_MONO WHITE, BLACK
    ON_MONO BLACK, WHITE
    ON_MONO WHITE, WHITE
    ON_MONO BLACK, BLACK
    note " from other places"
    PATTERN 1, 0, mono_bitmap
    ON_MONO WHITE, BLACK
    PATTERN 0, 1, mono_bitmap
    ON_MONO WHITE, BLACK
    PATTERN 10, -5, mono_bitmap
    ON_MONO WHITE, BLACK
    note " on a colour bitmap"
    mov di, color_bitmap
    SET_COLORS WHITE, BLACK
    PATTERN 0, 0, mono_bitmap
    call fill
    call show_picture
    SET_COLORS 0x0000ff, 0x00ff00
    call fill
    call show_picture
    note " transparent"
    mov word [draw_mode + DM_BK_MODE], TRANSPARENT
    SET_COLORS 0xff0000, 0x00ffff
    call fill
    call show_picture
    mov word [draw_mode + DM_BK_MODE], OPAQUE

    note "a pattern of colours"
    xor si, si
.colors:
    mov bx, si
    and bx, 7
    mov cx, si
    shr cx, 3
    mov ax, bx                  ; some colour that changes in both directions
    imul ax, 3
    add ax, cx
    and ax, 15
    shl ax, 2
    push bx
    mov bx, ax
    mov eax, [known_colors + bx]
    pop bx
    call set_pixel
    inc si
    cmp si, 64
    jb .colors
    call show_picture
    mov di, target2
    mov ax, 8
    mov bx, 8
    call make_color_bitmap
    SET_COLORS WHITE, BLACK
    PATTERN 0, 0, color_bitmap
    call fill
    call show_picture
    PATTERN 3, 2, color_bitmap
    call fill
    call show_picture
    note " on a monochrome bitmap"
    mov di, target
    PATTERN 0, 0, color_bitmap
    ON_MONO WHITE, BLACK
    ON_MONO 0x0000ff, BLACK

    note "no brush at all"
    BRUSH 1, 0, 0
    call fill
    call show_mono
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
origin: dw 0, 0
physical: dd 0
random: dd 0
random_bits: times 4 db 0
log_brush: times 14 db 0
mono_lines: times 16 db 0
pattern: db 0x01, 0x02, 0x04, 0xf8, 0x10, 0x20, 0x40, 0xc0
target: times BM_SIZE db 0
target2: times BM_SIZE db 0
solid:
    dd 0x000000, 0x040404, 0x080808, 0x101010, 0x202020, 0x303030, 0x3c3c3c, 0x404040, 0x444444, 0x505050
    dd 0x606060, 0x707070, 0x7f7f7f, 0x808080, 0x909090, 0xa0a0a0, 0xb0b0b0, 0xbcbcbc, 0xc0c0c0, 0xc4c4c4
    dd 0xd0d0d0, 0xe0e0e0, 0xf0f0f0, 0xf8f8f8, 0xfcfcfc, 0xffffff, 0x0000ff, 0x00ff00, 0xff0000, 0x000080
    dd 0x008000, 0x800000, 0x00ffff, 0xff00ff, 0xffff00, 0x123456, 0x654321, 0xc08040
solid_end:
brush: times 600 db 0
MODULE_END
