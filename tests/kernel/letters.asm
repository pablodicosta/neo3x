; SPDX-License-Identifier: GPL-2.0-or-later
; The display driver's ExtTextOut, StrBlt and GetCharWidth, with a small font of
; our own: places, clipping, backgrounds, bold letters, and the ways to widen a line.
%define MODULE 'LETTERS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "display.inc"

ETO_OPAQUE equ 2
ETO_CLIPPED equ 4
; DRAWMODE
DM_ALL_EXTRA equ 12
DM_BREAK_EXTRA equ 14
DM_BREAK_ERROR equ 16
DM_BREAK_REST equ 18
DM_BREAKS equ 20
DM_CHAR_EXTRA equ 22
; FONTINFO begins behind the start of the font file
FONT_INFO equ 0x42
FONT_TABLE equ 0x94
HEIGHT equ 10

; TEXT_OUT x, y, widths or 0, options: the text at [text], [count] letters, on
; the bitmap DS:DI, which it shows
%macro TEXT_OUT 4
    push word %3
    push word %4
    mov bx, %1
    mov cx, %2
    call text_out
%endmacro
text_out:
    push bp
    mov bp, sp
    pusha
    xor ax, ax
    mov dx, [bp + 6]            ; widths
    test dx, dx
    jz .no_widths
    mov ax, ds
.no_widths:
    mov si, [bp + 4]            ; options
    display ExtTextOut, ds, di, bx, cx, ds, word clip, ds, word [text], word [count], word [font_selector], FONT_INFO, ds, word draw_mode, ds, word form, ax, dx, ds, word box, si
    test dx, 0x8000
    jz .done
    note " failed"
.done:
    popa
    pop bp
    ret 4

%macro SHOW 0
    call show_bits
    note " "
%endmacro
%macro CLEAR 1
    mov al, %1
    call fill_bits
%endmacro

; How long the text is; and what remains of the rest that is shared out
%macro EXTENT 1                 ; widths or 0
    mov ax, %1
    call extent
%endmacro
extent:
    pusha
    mov dx, ax
    test ax, ax
    jz .no_widths
    mov ax, ds
.no_widths:
    mov cx, [count]
    neg cx
    display ExtTextOut, ds, di, 0, 0, ds, word clip, ds, word [text], cx, word [font_selector], FONT_INFO, ds, word draw_mode, ds, word form, ax, dx, 0, 0, 0
    logd " extent", dx, ax
    log "  break error", word [draw_mode + DM_BREAK_ERROR]
    popa
    ret

%macro SPREAD 6                 ; all extra, for each break, error, rest, breaks; for each letter
    mov word [draw_mode + DM_ALL_EXTRA], %1
    mov word [draw_mode + DM_BREAK_EXTRA], %2
    mov word [draw_mode + DM_BREAK_ERROR], %3
    mov word [draw_mode + DM_BREAK_REST], %4
    mov word [draw_mode + DM_BREAKS], %5
    mov word [draw_mode + DM_CHAR_EXTRA], %6
%endmacro
%macro SPREAD_TEXT 6
    SPREAD %1, %2, %3, %4, %5, %6
    EXTENT 0
    SPREAD %1, %2, %3, %4, %5, %6
    CLEAR 0x00
    TEXT_OUT 3, 2, 0, 0
    log "  break error", word [draw_mode + DM_BREAK_ERROR]
    SHOW
%endmacro

%macro WIDTHS 2                 ; first and last letter
    push ds
    pop es
    push di
    mov di, letter_widths
    mov cx, 12
    mov ax, 0x7777
    rep stosw
    pop di
    display GetCharWidth, ds, di, ds, word letter_widths, %1, %2, word [font_selector], FONT_INFO, ds, word draw_mode, ds, word form
    log " answer", ax
    logm "  widths", ds, word letter_widths, 24
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    call display_setup
    MOV_SEGMENT ax, 3
    mov [font_selector], ax
    mov es, ax
    mov [es:font_bits_pointer + 2], ax
    mov word [es:font_bits_pointer], font_bits
    mov di, mono1
    mov ax, 112
    mov bx, 14
    mov dx, 0x0101
    call make_bitmap
    SET_COLORS WHITE, BLACK

    note "opaque"
    TEXT_OUT 2, 2, 0, 0
    SHOW
    TEXT_OUT -5, 5, 0, 0
    SHOW
    TEXT_OUT 71, -4, 0, 0
    SHOW
    note "transparent"
    mov word [draw_mode + DM_BK_MODE], TRANSPARENT
    CLEAR 0xcc
    TEXT_OUT 9, 1, 0, 0
    SHOW
    SET_COLORS BLACK, WHITE
    CLEAR 0x00
    TEXT_OUT 12, 1, 0, 0
    SHOW
    note "clipped"
    mov word [draw_mode + DM_BK_MODE], OPAQUE
    mov dword [clip], 4 << 16 | 13
    mov dword [clip + 4], 9 << 16 | 30
    CLEAR 0x55
    TEXT_OUT 0, 2, 0, 0
    SHOW
    mov dword [clip], 0
    mov dword [clip + 4], 14 << 16 | 112

    note "with a box"
    mov dword [box], 1 << 16 | 20
    mov dword [box + 4], 9 << 16 | 60
    SET_COLORS WHITE, BLACK
    CLEAR 0x00
    TEXT_OUT 5, 3, 0, ETO_OPAQUE
    SHOW
    CLEAR 0x00
    TEXT_OUT 5, 3, 0, ETO_CLIPPED
    SHOW
    CLEAR 0x00
    TEXT_OUT 5, 3, 0, ETO_OPAQUE | ETO_CLIPPED
    SHOW
    mov word [draw_mode + DM_BK_MODE], TRANSPARENT
    CLEAR 0x00
    TEXT_OUT 5, 3, 0, ETO_OPAQUE
    SHOW
    CLEAR 0x00
    mov word [count], 0
    TEXT_OUT 5, 3, 0, ETO_OPAQUE
    SHOW
    mov word [count], TEXT_LENGTH
    mov word [draw_mode + DM_BK_MODE], OPAQUE

    note "widths of the caller"
    EXTENT widths
    CLEAR 0x00
    TEXT_OUT 3, 2, widths, 0
    SHOW

    note "wider"
    EXTENT 0
    SPREAD_TEXT 0, 0, 0, 0, 0, 2
    SPREAD_TEXT 0, 0, 0, 0, 0, -1
    SPREAD_TEXT 9, 3, 0, 0, 0, 0
    SPREAD_TEXT 7, 3, 1, 1, 2, 0
    SPREAD_TEXT 7, 2, 2, 1, 3, 1
    SPREAD 0, 0, 0, 0, 0, 0

    note "how bold a letter has to be: weights of the text and of the font"
    MOV_SEGMENT ax, 3
    mov es, ax
    mov word [count], 1
    xor si, si
.weight:
    mov ax, [weights + si]
    mov [form_weight], ax
    mov ax, [weights + si + 2]
    mov [es:font_weight], ax
    log " text", word [form_weight]
    log "  font", ax
    push es
    display ExtTextOut, ds, di, 0, 0, ds, word clip, ds, word [text], -1, word [font_selector], FONT_INFO, ds, word draw_mode, ds, word form, 0, 0, 0, 0, 0
    pop es
    log "  extent", ax
    add si, 4
    cmp si, weights_end - weights
    jb .weight
    mov word [es:font_weight], 400
    mov word [count], TEXT_LENGTH

    note "bold"
    mov word [form_weight], 700
    EXTENT 0
    mov word [form_simulation], 0x200
    EXTENT 0
    EXTENT widths
    CLEAR 0x00
    TEXT_OUT 3, 2, 0, 0
    SHOW
    CLEAR 0x00
    TEXT_OUT 3, 2, widths, 0
    SHOW
    mov word [draw_mode + DM_CHAR_EXTRA], 1
    EXTENT 0
    mov word [draw_mode + DM_CHAR_EXTRA], 0

    note "widths of letters"
    WIDTHS 32, 37
    mov word [form_weight], 400
    WIDTHS 32, 37
    mov word [form_simulation], 0
    WIDTHS 30, 37               ; (behind the last letter the original reads what is there)
    WIDTHS 35, 35
    mov word [draw_mode + DM_CHAR_EXTRA], 3
    WIDTHS 34, 36
    mov word [draw_mode + DM_CHAR_EXTRA], 0

    note "without a box"
    CLEAR 0x00
    display StrBlt, ds, di, 6, 1, ds, word clip, ds, word [text], word [count], word [font_selector], FONT_INFO, ds, word draw_mode, ds, word form
    SHOW
    mov cx, [count]
    neg cx
    display StrBlt, ds, di, 0, 0, ds, word clip, ds, word [text], cx, word [font_selector], FONT_INFO, ds, word draw_mode, ds, word form
    logd " extent", dx, ax

    note "in colour"
    mov di, color1
    mov ax, 100
    mov bx, 13
    call make_color_bitmap
    SET_COLORS 0x0000ff, 0x00ff00
    TEXT_OUT 1, 1, 0, 0
    call show_picture
    note " "
    mov word [draw_mode + DM_BK_MODE], TRANSPARENT
    SET_COLORS 0xff0000, 0x00ffff
    TEXT_OUT 30, 2, 0, ETO_OPAQUE | ETO_CLIPPED
    call show_picture
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
font_selector: dw 0
clip: dw 0, 0, 112, 14
box: dw 0, 0, 0, 0
text: dw letters
count: dw TEXT_LENGTH
letters: db '! $"#% &!'         ; & is not in the font
TEXT_LENGTH equ $ - letters
widths: dw 5, 5, 14, 9, 20, 2, 3, 0, 7
form:                           ; TEXTXFORM
    dw HEIGHT, 6, 0, 0
form_weight: dw 400
    db 0, 0, 0, 0, 0
form_simulation: dw 0
    dw 0
weights:
    dw 401, 400, 600, 400, 620, 400, 640, 400, 650, 400, 651, 400, 670, 400, 699, 400, 700, 400, 700, 600, 700, 650
    dw 700, 651, 700, 670, 700, 699, 700, 700, 900, 700, 400, 100, 700, 500, 600, 500, 1000, 700, 1000, 100
weights_end:
letter_widths: times 12 dw 0
mono1: times BM_SIZE db 0
color1: times BM_SIZE db 0

; A font of Windows 3.x in its own segment: six letters from the space on
SEGMENT_BEGIN 3, DATA | MOVEABLE | PRELOAD
    dw 0x300
    dd font_end
    times FONT_INFO - 6 db 0
    dw 0, 8, 96, 96, 8, 0, 0    ; type, points, resolution, ascent, leading
    db 0, 0, 0
font_weight: dw 400
    db 0
    dw 0, HEIGHT                ; the width of all letters: they differ
    db 0x20
    dw 6, 17                    ; average and largest width
    db 32, 37, 1, 0             ; first and last letter, the one for others, the break
    dw 10
    dd 0, 0
font_bits_pointer: dd 0
    dd font_bits
    db 0
    dd 2                        ; letters of different widths
    dw 0, 0, 0
    dd 0
    times 4 dd 0
    times FONT_TABLE - ($ - $$) db 0
    dw 4
    dd glyph0
    dw 3
    dd glyph1
    dw 8
    dd glyph2
    dw 9
    dd glyph3
    dw 17
    dd glyph4
    dw 1
    dd glyph5
    dw 0
    dd font_end
font_bits:
%assign seed 7
%macro COLUMN 1                 ; pixels: a part of a letter, with frame and noise
    %assign line 0
    %rep HEIGHT
        %assign seed (seed * 25173 + 13849) & 0xffff
        %if line == 0 || line == HEIGHT - 1
            db (0xff << (8 - %1)) & 0xff
        %else
            db ((seed >> 7) << (8 - %1)) & 0xff
        %endif
        %assign line line + 1
    %endrep
%endmacro
glyph0: times HEIGHT db 0
glyph1: COLUMN 3
glyph2: COLUMN 8
glyph3: COLUMN 8
    COLUMN 1
glyph4: COLUMN 8
    COLUMN 8
    COLUMN 1
glyph5: COLUMN 1
font_end:
    times 256 db 0              ; the original reads on behind the last letter
MODULE_END
