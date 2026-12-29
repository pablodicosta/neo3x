; SPDX-License-Identifier: GPL-2.0-or-later
; Draws with GDI and USER over the whole screen, which has to have 640x480
; pixels, and asks for pictures of it. In the 16 colours that a VGA has, and
; inverts only black and white, so that a screen of 24 bits looks the same.
%define MODULE 'DRAWS'
%define HEAP_SIZE 0x1000
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_BEGIN 3, CODE | MOVEABLE | PRELOAD
SEGMENT_AGAIN 1
%include "log.inc"
%include "ask.inc"
%include "picture.inc"

BLACK   equ 0
WHITE   equ 0xffffff
RED     equ 0x0000ff
MAROON  equ 0x000080
LIME    equ 0x00ff00
GREEN   equ 0x008000
BLUE    equ 0xff0000
NAVY    equ 0x800000
YELLOW  equ 0x00ffff
OLIVE   equ 0x008080
CYAN    equ 0xffff00
TEAL    equ 0x808000
FUCHSIA equ 0xff00ff
PURPLE  equ 0x800080
GREY    equ 0x808080
SILVER  equ 0xc0c0c0
SRCCOPY   equ 0x00cc0020
SRCPAINT  equ 0x00ee0086
SRCAND    equ 0x008800c6
SRCINVERT equ 0x00660046
PATCOPY   equ 0x00f00021
PATINVERT equ 0x005a0049
WHITENESS equ 0x00ff0062
BLACKNESS equ 0x00000042
TRANSPARENT_MODE equ 1
OPAQUE_MODE      equ 2

; What a function made is selected into the screen's device context.
%macro USE 1+
    gdi %1
    gdi SelectObject, [dc], ax
%endmacro
%macro PEN 3                    ; style, width, colour
    USE CreatePen, %1, %2, dword %3
%endmacro
%macro BRUSH 1
    USE CreateSolidBrush, dword %1
%endmacro
%macro STOCK 1                  ; 0 white brush, 5 no brush, 7 black pen, 8 no pen, 13 the system's font
    USE GetStockObject, %1
%endmacro
; height, angle in 1/10 degrees, weight, italic, underlined, struck out, pitch and
; family, name; of any character set
%macro FONT 8
    TEXT %8
    USE CreateFont, %1, 0, %2, %2, %3, %4, %5, %6, 1, 0, 0, 0, %7, ds, last_text
%endmacro
%macro WRITE 3                  ; x, y, text
    TEXT %3
    gdi TextOut, [dc], %1, %2, ds, last_text, %strlen(%3)
%endmacro
; Has a picture of a scene taken, and wipes it.
%macro PICTURE 1
    TAKE_PICTURE %1
    gdi RestoreDC, [dc], -1
    gdi SaveDC, [dc]
    gdi PatBlt, [dc], 0, 0, 640, 480, dword WHITENESS
%endmacro

start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, [instance]
    user ShowCursor, 0
    START_CLOCK
    user GetDC, 0
    mov [dc], ax
    gdi SaveDC, [dc]
    gdi PatBlt, [dc], 0, 0, 640, 480, dword WHITENESS

    CALL_SEGMENT 3, draw_shapes
    PICTURE 'shapes'
    CALL_SEGMENT 3, draw_bitmaps
    PICTURE 'bitmaps'
    call draw_text
    PICTURE 'text'
    call draw_regions
    PICTURE 'regions'

    user ReleaseDC, 0, [dc]
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 3

; --- lines and areas

draw_shapes:
    ; The styles of pens, on both backgrounds, along and across
%assign style 0
%rep 5
    PEN style, 1, BLUE
    gdi SetBkMode, [dc], OPAQUE_MODE
    gdi SetBkColor, [dc], dword YELLOW
    gdi MoveTo, [dc], 10, 10 + style * 8
    gdi LineTo, [dc], 200, 10 + style * 8
    gdi MoveTo, [dc], 210 + style * 8, 10
    gdi LineTo, [dc], 230 + style * 8, 60
    gdi SetBkMode, [dc], TRANSPARENT_MODE
    gdi MoveTo, [dc], 10, 14 + style * 8
    gdi LineTo, [dc], 200, 17 + style * 8
    %assign style style + 1
%endrep
    ; Thick ones
%assign width 2
%rep 5
    PEN 0, width, MAROON
    gdi MoveTo, [dc], 290 + width * 16, 10
    gdi LineTo, [dc], 270 + width * 16, 60
    %assign width width + 3
%endrep
    PEN 6, 7, GREEN             ; inside its frame
    BRUSH SILVER
    gdi Rectangle, [dc], 560, 10, 630, 60

    ; The hatches, with and without their background
    gdi SetBkColor, [dc], dword CYAN
%assign hatch 0
%rep 6
    PEN 0, 1, BLACK
    USE CreateHatchBrush, hatch, dword RED
    gdi SetBkMode, [dc], OPAQUE_MODE
    gdi Rectangle, [dc], 10 + hatch * 50, 70, 55 + hatch * 50, 110
    gdi SetBkMode, [dc], TRANSPARENT_MODE
    gdi Ellipse, [dc], 10 + hatch * 50, 115, 55 + hatch * 50, 155
    %assign hatch hatch + 1
%endrep

    ; Round shapes
    PEN 0, 1, NAVY
    BRUSH TEAL
    gdi RoundRect, [dc], 320, 70, 400, 110, 20, 16
    PEN 0, 3, PURPLE
    gdi Ellipse, [dc], 410, 70, 500, 110
    gdi Pie, [dc], 510, 70, 570, 130, 570, 90, 520, 60
    gdi Chord, [dc], 575, 70, 635, 130, 635, 100, 575, 120
    PEN 2, 1, BLACK
    gdi Arc, [dc], 320, 115, 400, 155, 320, 115, 400, 155
    gdi Ellipse, [dc], 410, 120, 500, 155

    ; Areas with corners: alternate and winding
    PEN 0, 1, BLACK
    BRUSH YELLOW
    gdi SetPolyFillMode, [dc], 1
    gdi Polygon, [dc], ds, word star, 5
    gdi SetWindowOrg, [dc], -160, 0
    gdi SetPolyFillMode, [dc], 2
    BRUSH LIME
    gdi Polygon, [dc], ds, word star, 5
    gdi SetWindowOrg, [dc], -320, 0
    PEN 3, 1, FUCHSIA
    gdi Polyline, [dc], ds, word star, 5
    gdi SetWindowOrg, [dc], 0, 0
    PEN 0, 1, BLACK
    BRUSH OLIVE
    gdi SetPolyFillMode, [dc], 1
    gdi PolyPolygon, [dc], ds, word frames, ds, word frames_points, 2

    ; How lines are combined with what is there, in black and white
    STOCK 4
    STOCK 7
    gdi Rectangle, [dc], 10, 340, 330, 400
    PEN 0, 5, WHITE
%assign mode 1
%rep 16
    gdi SetROP2, [dc], mode
    gdi MoveTo, [dc], mode * 19, 330
    gdi LineTo, [dc], mode * 19, 410
    %assign mode mode + 1
%endrep
    gdi SetROP2, [dc], 13

    ; In units of a tenth of a millimeter
    gdi SetMapMode, [dc], 2
    PEN 0, 10, RED
    BRUSH WHITE
    gdi Ellipse, [dc], 1200, -1200, 1700, -1500
    retf

; --- bitmaps

draw_bitmaps:
    gdi CreateCompatibleDC, [dc]
    mov [memory_dc], ax
    ; One of more than 64 KB, also with 16 colours
    gdi CreateCompatibleBitmap, [dc], 600, 400
    mov [large], ax
    gdi SelectObject, [memory_dc], ax
    mov [usual_bitmap], ax
    gdi PatBlt, [memory_dc], 0, 0, 600, 400, dword WHITENESS
%assign band 0
%rep 10
    gdi CreateSolidBrush, dword (band & 1) * 0x0000ff + ((band >> 1) & 1) * 0x00ff00 + ((band >> 2) & 1) * 0xff0000
    gdi SelectObject, [memory_dc], ax
    gdi Ellipse, [memory_dc], band * 25, band * 20, 600 - band * 25, 400 - band * 20
    %assign band band + 1
%endrep
    gdi BitBlt, [dc], 10, 10, 300, 200, [memory_dc], 5, 100, dword SRCCOPY
    gdi SetStretchBltMode, [dc], 3
    gdi StretchBlt, [dc], 320, 10, 150, 100, [memory_dc], 0, 0, 600, 400, dword SRCCOPY
    gdi StretchBlt, [dc], 480, 10, 150, 100, [memory_dc], 280, 0, 40, 25, dword SRCCOPY
    gdi StretchBlt, [dc], 469, 120, -150, 90, [memory_dc], 0, 150, 300, 90, dword SRCCOPY
    gdi StretchBlt, [dc], 480, 209, 150, -90, [memory_dc], 0, 150, 150, 90, dword SRCCOPY
    ; From one place of the bitmap to another that overlaps it, then all of its end
    gdi BitBlt, [memory_dc], 10, 210, 580, 180, [memory_dc], 0, 200, dword SRCCOPY
    gdi BitBlt, [dc], 10, 220, 300, 60, [memory_dc], 300, 340, dword SRCCOPY

    ; One of a bit for each pixel: it gets the colours of the text and behind it
    gdi CreateBitmap, 32, 16, 1, 1, ds, word arrow
    mov [mono], ax
    gdi SelectObject, [memory_dc], ax
    gdi SetTextColor, [dc], dword NAVY
    gdi SetBkColor, [dc], dword YELLOW
    gdi BitBlt, [dc], 320, 220, 32, 16, [memory_dc], 0, 0, dword SRCCOPY
    gdi StretchBlt, [dc], 360, 220, 96, 60, [memory_dc], 0, 0, 32, 16, dword SRCCOPY
    gdi SetTextColor, [dc], dword BLACK
    gdi SetBkColor, [dc], dword WHITE
    BRUSH RED
%assign number 0
%rep 8
    gdi BitBlt, [dc], 320 + number * 38, 290, 32, 16, [memory_dc], 0, 0, dword [operations + number * 4]
    %assign number number + 1
%endrep
    ; From colours to one bit: what has the colour behind the text becomes white
    gdi CreateBitmap, 100, 60, 1, 1, dword 0
    gdi SelectObject, [memory_dc], ax
    gdi SetBkColor, [dc], dword LIME
    gdi BitBlt, [memory_dc], 0, 0, 100, 60, [dc], 340, 20, dword SRCCOPY
    gdi SetBkColor, [dc], dword WHITE
    gdi BitBlt, [dc], 470, 220, 100, 60, [memory_dc], 0, 0, dword SRCCOPY

    ; Brushes from bitmaps, of one bit and of colours
    gdi CreateBitmap, 8, 8, 1, 1, ds, word checks
    USE CreatePatternBrush, ax
    gdi SetTextColor, [dc], dword GREEN
    gdi SetBkColor, [dc], dword CYAN
    gdi PatBlt, [dc], 10, 290, 100, 40, dword PATCOPY
    gdi SelectObject, [memory_dc], [large]
    gdi CreateCompatibleBitmap, [dc], 8, 8
    mov [small], ax
    gdi SelectObject, [memory_dc], ax
    gdi BitBlt, [memory_dc], 0, 0, 8, 8, [dc], 338, 230, dword SRCCOPY
    gdi SelectObject, [memory_dc], [large]
    USE CreatePatternBrush, [small]
    gdi RoundRect, [dc], 120, 290, 220, 330, 20, 20
    gdi PatBlt, [dc], 230, 290, 80, 40, dword PATCOPY

    ; Pictures that do not depend on the device: 4 bits a pixel, and runs of 8 bits
    gdi SetDIBitsToDevice, [dc], 10, 340, 32, 16, 0, 0, 0, 16, ds, word picture_bits, ds, word picture_header, 0
    gdi StretchDIBits, [dc], 50, 340, 96, 48, 0, 0, 32, 16, ds, word picture_bits, ds, word picture_header, 0, dword SRCCOPY
    gdi CreateDIBitmap, [dc], ds, word picture_header, dword 4, ds, word picture_bits, ds, word picture_header, 0
    gdi SelectObject, [memory_dc], ax
    gdi BitBlt, [dc], 160, 340, 32, 16, [memory_dc], 0, 0, dword SRCCOPY
    gdi StretchBlt, [dc], 200, 340, 160, 80, [memory_dc], 0, 0, 32, 16, dword SRCCOPY
    gdi SelectObject, [memory_dc], [usual_bitmap]
    gdi DeleteDC, [memory_dc]

    ; Pictures of the display driver's own file
%assign number 0
%rep 5
    user LoadIcon, 0, dword 32512 + number
    user DrawIcon, [dc], 380 + number * 40, 340, ax
    %assign number number + 1
%endrep
    retf

SEGMENT_AGAIN 1

; --- text

draw_text:
    gdi SetBkColor, [dc], dword YELLOW
    gdi SetTextColor, [dc], dword NAVY
    WRITE 10, 10, 'The font of the system, on its background'
    gdi SetBkMode, [dc], TRANSPARENT_MODE
    WRITE 10, 30, 'and without'
    gdi SetTextCharacterExtra, [dc], 3
    WRITE 120, 30, 'with more space'
    gdi SetTextCharacterExtra, [dc], 0
    gdi SetBkMode, [dc], OPAQUE_MODE
    TEXT 'cut off, and more than the text in its colour'
    gdi ExtTextOut, [dc], 300, 32, 6, ds, word cut, ds, last_text, 45, dword 0
    TEXT 'widths'
    gdi ExtTextOut, [dc], 480, 32, 0, dword 0, ds, last_text, 6, ds, word widths
    gdi SetTextJustification, [dc], 60, 5
    WRITE 330, 10, 'this line has room between its words'
    gdi SetTextJustification, [dc], 0, 0

    gdi SetTextColor, [dc], dword BLACK
    gdi SetBkColor, [dc], dword WHITE
    ; Fonts of dots: also made larger, bold, slanted and underlined by GDI
    FONT 13, 0, 400, 0, 0, 0, 0x22, 'MS Sans Serif'
    WRITE 10, 60, 'MS Sans Serif, 13 dots: The quick brown fox jumps over the lazy dog.'
    FONT 13, 0, 700, 1, 0, 0, 0x22, 'MS Sans Serif'
    WRITE 10, 76, 'bold and slanted'
    FONT 13, 0, 400, 0, 1, 1, 0x22, 'MS Sans Serif'
    WRITE 140, 76, 'underlined and struck out'
    FONT 32, 0, 400, 0, 0, 0, 0x12, 'MS Serif'
    WRITE 300, 76, 'MS Serif, 32'
    FONT 12, 0, 400, 0, 0, 0, 0x31, 'Courier'
    WRITE 10, 95, 'Courier 0123456789'
    ; Fonts of outlines
%assign size 10
%assign row 120
%rep 5
    FONT -size, 0, 400, 0, 0, 0, 0x22, 'Arial'
    WRITE 10, row, 'Arial: Hamburgefonts 123'
    FONT -size, 0, 700, 1, 0, 0, 0x12, 'Times New Roman'
    WRITE 330, row, 'Times: Hamburgefonts'
    %assign row row + size + size / 4 + 2
    %assign size size + 6
%endrep
    gdi SetBkMode, [dc], TRANSPARENT_MODE
    gdi SetTextColor, [dc], dword RED
%assign turn 0
%rep 8
    FONT -16, turn * 450, 400, 0, 0, 0, 0x22, 'Arial'
    WRITE 100, 400, '   turned'
    %assign turn turn + 1
%endrep
    FONT -90, 0, 400, 0, 0, 0, 0x22, 'Arial'
    gdi SetTextColor, [dc], dword TEAL
    WRITE 200, 350, 'Large'
    FONT 24, 0, 400, 0, 0, 0, 0xf2, 'Modern'
    WRITE 460, 350, 'Modern: strokes'

    ; USER's
    STOCK 13
    gdi SetTextColor, [dc], dword BLACK
    TEXT 'DrawText puts &words into a rectangle, in the middle of each line'
    user DrawText, [dc], ds, last_text, -1, ds, word paragraph, 0x11
    TEXT 'a', 9, 'tab', 9, 'and another'
    user TabbedTextOut, [dc], 460, 380, ds, last_text, 17, 0, dword 0, 460
    gdi GetStockObject, 4
    TEXT 'grey text'
    user GrayString, [dc], ax, dword 0, ds, last_text, 9, 460, 445, 0, 0
    ret

; --- parts of the screen

draw_regions:
    ; Drawing only inside an ellipse without a rectangle
    gdi CreateEllipticRgn, 10, 10, 210, 150
    gdi SelectClipRgn, [dc], ax
    gdi ExcludeClipRect, [dc], 80, 60, 140, 100
    USE CreateHatchBrush, 3, dword BLUE
    gdi PatBlt, [dc], 0, 0, 220, 160, dword PATCOPY
    PEN 0, 9, RED
    gdi MoveTo, [dc], 0, 0
    gdi LineTo, [dc], 220, 160
    PEN 1, 1, BLACK
    gdi MoveTo, [dc], 0, 155
    gdi LineTo, [dc], 220, 5
    FONT -30, 0, 700, 0, 0, 0, 0x22, 'Arial'
    WRITE 15, 30, 'Clipped text'
    STOCK 13
    WRITE 12, 105, 'and that of the system, too long'
    gdi SelectClipRgn, [dc], 0

    ; Regions
    gdi CreateEllipticRgn, 230, 10, 290, 80
    mov [region], ax
    gdi CreateSolidBrush, dword LIME
    gdi FillRgn, [dc], [region], ax
    gdi GetStockObject, 4
    gdi FrameRgn, [dc], [region], ax, 4, 2
    gdi CreateRectRgn, 285, 5, 330, 40
    mov [region], ax
    STOCK 4
    gdi PaintRgn, [dc], [region]
    gdi CreateEllipticRgn, 300, 0, 350, 50
    gdi InvertRgn, [dc], ax

    ; Filling up to a border, and what has one colour
    PEN 0, 1, BLACK
    STOCK 5
    gdi Ellipse, [dc], 360, 10, 460, 80
    gdi Ellipse, [dc], 400, 30, 500, 100
    BRUSH YELLOW
    gdi ExtFloodFill, [dc], 380, 45, dword BLACK, 0
    BRUSH FUCHSIA
    gdi ExtFloodFill, [dc], 430, 55, dword WHITE, 1
    USE CreateHatchBrush, 5, dword GREEN
    gdi ExtFloodFill, [dc], 480, 70, dword WHITE, 1

    ; Pixels
    mov si, 0
.pixel:
    mov ax, si
    shl ax, 1
    add ax, 520
    mov bx, si
    imul bx, bx
    shr bx, 5
    add bx, 10
    push si
    gdi SetPixel, [dc], ax, bx, dword RED
    pop si
    inc si
    cmp si, 50
    jb .pixel
    gdi GetPixel, [dc], 520, 10
    logd "a pixel that was set", dx, ax
    gdi GetPixel, [dc], 521, 10
    logd " and the one beside it", dx, ax
    gdi GetPixel, [dc], 700, 10
    logd " and one outside", dx, ax

    ; USER's
    gdi GetStockObject, 4
    user FrameRect, [dc], ds, word box, ax
    gdi CreateSolidBrush, dword SILVER
    user FillRect, [dc], ds, word inner_box, ax
    user DrawFocusRect, [dc], ds, word focus_box
    user InvertRect, [dc], ds, word half_box
    ; What was drawn at the left, moved, also over itself
    user ScrollDC, [dc], 0, 170, ds, word left_part, dword 0, 0, dword 0
    user ScrollDC, [dc], 25, -10, ds, word lower_part, ds, word lower_part, 0, dword 0
    ret

SEGMENT_AGAIN 2
instance: dw 0
dc: dw 0
memory_dc: dw 0
large: dw 0
small: dw 0
mono: dw 0
usual_bitmap: dw 0
region: dw 0
star: dw 80, 170, 130, 310, 10, 220, 150, 220, 30, 310
frames: dw 500, 170, 620, 180, 610, 310, 490, 300, 530, 200, 580, 210, 570, 280
frames_points: dw 4, 3
operations: dd SRCCOPY, SRCPAINT, SRCAND, SRCINVERT, 0x00330008, 0x00c000ca, 0x00b8074a, 0x00e20746
cut: dw 295, 28, 470, 42
widths: dw 14, 8, 12, 9, 20, 10
paragraph: dw 460, 390, 630, 440
box: dw 400, 120, 600, 220
inner_box: dw 410, 130, 500, 210
focus_box: dw 510, 130, 590, 210
half_box: dw 520, 140, 580, 170
left_part: dw 0, 0, 350, 160
lower_part: dw 0, 180, 400, 330
align 2
arrow:                          ; 32 x 16, one bit a pixel
%assign line 0
%rep 8
    dw 0x0000, 0xffff >> line
    %assign line line + 1
%endrep
%rep 8
    dw 0xf00f, 0xff00
%endrep
checks: dw 0x0f, 0x0f, 0x0f, 0x3c, 0xf0, 0xf0, 0xf0, 0xc3
picture_header:                 ; 32 x 16, 4 bits a pixel, the VGA's colours
    dd 40, 32, 16
    dw 1, 4
    dd 0, 0, 0, 0, 0, 0
    dd 0x000000, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080, 0x008080, 0x808080
    dd 0xc0c0c0, 0xff0000, 0x00ff00, 0xffff00, 0x0000ff, 0xff00ff, 0x00ffff, 0xffffff
picture_bits:
%assign line 0
%rep 16
    db line * 0x11, 0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef, 0xff, 0xf0, 0x00, 0x99, 0xaa, 0xcc, line * 0x11
    %assign line line + 1
%endrep
MODULE_END
