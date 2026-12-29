; SPDX-License-Identifier: GPL-2.0-or-later
; The display driver's Output, Pixel and ScanLR: lines of every style, direction
; and slope, how they mix with what is there, clipping, and lines of a filled
; area.
%define MODULE 'LINES'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "display.inc"

SCANLINES equ 4
POLYLINE equ 18
BEGIN_SCANS equ 80
END_SCANS equ 81
R2_COPYPEN equ 13
R2_XORPEN equ 7
MIDDLE equ 24

%macro PEN 2                    ; style, colour, for the bitmap DS:DI
    mov word [log_pen], %1
    mov dword [log_pen + 6], %2
    call realize_pen
%endmacro
realize_pen:
    pusha
    display RealizeObject, ds, di, 1, ds, word log_pen, ds, word pen, 0, 0
    test ax, ax
    jnz .done
    note "no pen"
.done:
    popa
    ret

; CX points at SI, with the pen
polyline:
    pusha
    display Output, ds, di, POLYLINE, cx, ds, si, ds, word pen, 0, 0, ds, word draw_mode, ds, word clip
    popa
    ret

; One line from the middle to a place at the edge of the bitmap for each place
; from [first] in steps of [step]; or back, with [back]
star:
    pusha
    mov bp, [first]
.next:
    mov ax, bp                  ; along the edge, 0 to 4 * 46
    call edge_place
    mov dword [points], MIDDLE << 16 | MIDDLE
    mov [points + 4], ax
    mov [points + 6], bx
    cmp word [back], 0
    je .forward
    mov eax, [points]
    xchg eax, [points + 4]
    mov [points], eax
.forward:
    push bp
    mov cx, 2
    mov si, points
    call polyline
    pop bp
    add bp, [step]
    cmp bp, 4 * 46
    jb .next
    popa
    ret
edge_place:                     ; AX -> AX, BX: 1 to 47
    xor dx, dx
    mov bx, 46
    div bx
    inc dx
    mov bx, 48
    sub bx, dx                  ; DX goes up, BX down
    cmp ax, 1
    jb .top
    je .right
    cmp ax, 2
    je .bottom
    mov ax, 1
    ret
.top:
    mov ax, dx
    mov bx, 1
    ret
.right:
    mov ax, 47
    mov bx, dx
    ret
.bottom:
    mov ax, bx
    mov bx, 47
    ret

; What Output answers: only -1 is known to have a meaning, "cannot do this".
%macro ANSWER 1
    cmp ax, -1
    sete al
    mov ah, 0
    log %strcat(%1, ' cannot be done'), ax
%endmacro

%macro CLEAR 1
    mov al, %1
    call fill_bits
%endmacro

; Lines of a style, with an opaque background and without
all_styles:
    mov word [step], 23
    xor si, si
.style:
    PEN si, BLACK
    mov word [draw_mode + DM_BK_MODE], TRANSPARENT
    CLEAR 0xff
    call star
    call show_bits
    note " "
    inc si
    cmp si, 5
    jb .style
    ret

start:
    kernel InitTask
    kernel WaitEvent, 0
    call display_setup
    mov di, mono1
    mov ax, 48
    mov bx, 48
    mov dx, 0x0101
    call make_bitmap
    SET_COLORS WHITE, BLACK

    note "lines from the middle"
    mov word [draw_mode], R2_XORPEN
    PEN 0, WHITE
    mov word [step], 21
    mov word [first], 0
.solid:
    CLEAR 0
    call star
    call show_bits
    note " "
    add word [first], 5
    cmp word [first], 20
    jbe .solid
    note "and to it"
    mov word [back], 1
    mov word [first], 3
    mov word [step], 17
    CLEAR 0
    call star
    call show_bits
    mov word [back], 0

    note "styles"
    mov word [draw_mode], R2_COPYPEN
    mov word [first], 0
    call all_styles
    mov word [first], 9
    mov word [back], 1
    call all_styles
    mov word [back], 0

    note "lines that go on"
    mov word [step], 1
    mov si, 1
.long:
    PEN si, BLACK
    CLEAR 0xff
    push si
    mov cx, (corner_end - corner) / 4
    mov si, corner
    call polyline
    pop si
    call show_bits
    note " "
    inc si
    cmp si, 5
    jb .long

    note "a style with its background"
    mov di, color1
    mov ax, 40
    mov bx, 6
    call make_color_bitmap
    mov word [draw_mode + DM_BK_MODE], OPAQUE
    SET_COLORS 0x0000ff, BLACK
    mov cx, 2
    mov si, 1
.opaque:
    PEN si, 0x00ff00
    mov [flat + 2], si
    mov [flat + 6], si
    push si
    mov si, flat
    call polyline
    pop si
    inc si
    cmp si, 5
    jb .opaque
    call show_picture

    note "how a pen mixes"
    mov di, mono2
    mov ax, 16
    mov bx, 17
    mov dx, 0x0101
    call make_bitmap
    mov si, 1
.mix:
    CLEAR 0x0f
    PEN 0, WHITE
    mov [draw_mode], si
    mov [flat], word 0
    mov [flat + 4], word 8
    mov [flat + 2], si
    mov [flat + 6], si
    push si
    mov cx, 2
    mov si, flat
    call polyline
    PEN 0, BLACK
    mov si, flat
    add word [flat], 8
    add word [flat + 4], 8
    call polyline
    pop si
    les bx, [di + BM_BITS]
    add bx, si
    add bx, si
    log " ", word [es:bx]
    inc si
    cmp si, 16
    jbe .mix
    mov word [draw_mode], R2_COPYPEN

    note "clipped"
    mov di, mono1
    CLEAR 0
    PEN 0, WHITE
    mov dword [clip], 10 << 16 | 13
    mov dword [clip + 4], 30 << 16 | 37
    mov word [first], 4
    mov word [step], 13
    call star
    call show_bits
    mov dword [clip], 0
    mov dword [clip + 4], 48 << 16 | 48
    note " by the bitmap"
    CLEAR 0
    mov cx, 5
    mov si, outside
    call polyline
    call show_bits

    note "no pen, one point, the same point twice"
    CLEAR 0
    mov cx, 1
    mov si, flat
    call polyline
    mov cx, 2
    mov si, same
    call polyline
    PEN 5, WHITE
    mov cx, 2
    mov si, flat
    call polyline
    les bx, [di + BM_BITS]
    mov cx, 48 * 3
    xor ax, ax
.any:
    or ax, [es:bx]
    add bx, 2
    loop .any
    log " ", ax

    note "lines of an area"
    CLEAR 0
    mov word [log_brush], 2
    mov dword [log_brush + 2], WHITE
    mov word [log_brush + 6], 3
    display RealizeObject, ds, di, 2, ds, word log_brush, ds, word brush, 0, 0
    PEN 0, WHITE
    display Output, ds, di, BEGIN_SCANS, 0, 0, 0, 0, 0, 0, 0, ds, word draw_mode, ds, word clip
    ANSWER " begin"
    display Output, ds, di, SCANLINES, 3, ds, word scan1, ds, word pen, 0, 0, ds, word draw_mode, ds, word clip
    ANSWER " with a pen"
    display Output, ds, di, SCANLINES, 2, ds, word scan2, 0, 0, ds, word brush, ds, word draw_mode, ds, word clip
    ANSWER " with a brush"
    display Output, ds, di, SCANLINES, 2, ds, word scan3, ds, word pen, ds, word brush, ds, word draw_mode, ds, word clip
    display Output, ds, di, SCANLINES, 2, ds, word scan4, ds, word pen, 0, 0, ds, word draw_mode, ds, word clip
    display Output, ds, di, END_SCANS, 0, 0, 0, 0, 0, 0, 0, ds, word draw_mode, ds, word clip
    ANSWER " end"
    call show_bits
    display Output, ds, di, 7, 2, ds, word flat, ds, word pen, 0, 0, ds, word draw_mode, ds, word clip
    ANSWER " an ellipse"
    note " of a hatch: with its background, without, and inverting"
    mov di, color1
    CLEAR 0xff
    SET_COLORS 0x0000ff, 0x00ff00
    mov dword [clip + 4], 6 << 16 | 40
    mov word [scan1 + 2], 1
    mov si, scan_modes
.scan:
    lodsd
    mov [log_brush + 2], eax
    mov eax, [draw_mode + DM_BK_COLOR]
    mov [log_brush + 8], eax
    display RealizeObject, ds, di, 2, ds, word log_brush, ds, word brush, 0, 0
    lodsw
    mov [draw_mode], ax
    lodsw
    mov [draw_mode + DM_BK_MODE], ax
    display Output, ds, di, SCANLINES, 3, ds, word scan1, 0, 0, ds, word brush, ds, word draw_mode, ds, word clip
    inc word [scan1 + 2]
    cmp word [scan1 + 2], 3
    jne .colors
    SET_COLORS WHITE, BLACK
.colors:
    cmp si, scan_modes_end
    jb .scan
    call show_picture
    mov dword [clip + 4], 48 << 16 | 48
    mov dword [draw_mode], OPAQUE << 16 | R2_COPYPEN
    SET_COLORS WHITE, BLACK
    mov di, mono1

    note "single pixels"
    mov di, mono2
    CLEAR 0x33
    mov si, 1
.pixel:
    mov [draw_mode], si
    mov word [column], 0
.column:
    mov eax, WHITE
    test word [column], 1
    jz .white
    xor eax, eax
.white:
    mov edx, eax
    shr edx, 16
    call physical_color
    display Pixel, ds, di, word [column], si, dx, ax, ds, word draw_mode
    mov [returned], ax
    mov [returned + 2], dx
    inc word [column]
    cmp word [column], 8
    jb .column
    les bx, [di + BM_BITS]
    add bx, si
    add bx, si
    log " ", word [es:bx]
    inc si
    cmp si, 16
    jbe .pixel
    logd " returns", word [returned + 2], word [returned]
    display Pixel, ds, di, 16, 3, 0, 0, 0, 0
    logd " right of it", dx, ax
    display Pixel, ds, di, 3, -1, 0, 0, 0, 0
    logd " above it", dx, ax
    display Pixel, ds, di, 3, 17, 0, 0, ds, word draw_mode
    logd " below it", dx, ax

    note "searches"
    les bx, [di + BM_BITS]
    mov word [es:bx], 0x1c0e
    mov ax, 0xffff
    mov dx, 0x00ff
    call physical_color
    mov [white_there], ax
    mov [white_there + 2], dx
    xor si, si
.search:
    log " style", si
    mov word [column], 0
.from:
    display ScanLR, ds, di, word [column], 0, word [white_there + 2], word [white_there], si
    mov bx, [column]
    mov [found + bx], al
    inc word [column]
    cmp word [column], 16
    jb .from
    logm "  white", ds, word found, 16
    inc si
    cmp si, 4
    jb .search
    display ScanLR, ds, di, 16, 0, 0, 0, 0
    log " right of it", ax
    display ScanLR, ds, di, 3, 17, 0, 0, 0
    log " below it", ax
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
log_pen: dw 0, 0, 0, 0, 0
log_brush: times 14 db 0
clip: dw 0, 0, 48, 48     ; GDI never gives one that is larger than the bitmap
points: dw 0, 0, 0, 0
first: dw 0
step: dw 0
back: dw 0
column: dw 0
returned: dd 0
white_there: dd 0
found: times 16 db 0
flat: dw 0, 0, 40, 0
same: dw 3, 3, 3, 3
corner: dw 2, 2, 25, 2, 45, 9, 40, 40, 33, 44, 5, 44, 5, 20, 30, 38, 17, 11, 3, 13
corner_end:
outside: dw -10, 20, 30, -9, 70, 30, 20, 70, -10, 20
scan_modes:                     ; the hatch's colour, how to draw
    dd 0x00ffff
    dw R2_COPYPEN, OPAQUE
    dd 0x00ffff
    dw R2_COPYPEN, TRANSPARENT
    dd WHITE
    dw R2_XORPEN, OPAQUE
    dd WHITE
    dw R2_XORPEN, TRANSPARENT
scan_modes_end:
scan1: dw 0, 5, 3, 20, 30, 41
scan2: dw 0, 7, 1, 47
scan3: dw 0, 9, 1, 47
scan4: dw 0, 11, 20, 10
pen: times 100 db 0
brush: times 600 db 0
mono1: times BM_SIZE db 0
mono2: times BM_SIZE db 0
color1: times BM_SIZE db 0
MODULE_END
