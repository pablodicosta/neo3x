; SPDX-License-Identifier: GPL-2.0-or-later
; A program's palette on a screen with 256 colours: where its colours go, which
; ones never change, palette animation, and a second palette in the background.
%define MODULE 'PALETTE'
%define HEAP_SIZE 0x1000
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
%define GDI_GetDeviceCaps 80
%define GDI_CreatePalette 360
%define GDI_AnimatePalette 367
%define GDI_GetNearestPaletteIndex 370
%define GDI_SetSystemPaletteUse 373
%define GDI_GetSystemPaletteUse 374
%define GDI_GetSystemPaletteEntries 375
%define USER_SelectPalette 282
%define USER_RealizePalette 283
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "ask.inc"
%include "picture.inc"
%macro CAPS 2
    gdi GetDeviceCaps, [dc], %2
    log %1, ax
%endmacro
%macro SYSTEM_PALETTE 1
    note %1
    gdi GetSystemPaletteEntries, [dc], 0, 256, ds, word entries
    call log_entries
%endmacro
start:
    kernel InitTask
    kernel WaitEvent, 0
    user InitApp, di
    START_CLOCK
    user ShowCursor, 0          ; an S3 card shows the pointer without the screen's memory
    user GetDC, 0
    mov [dc], ax
    CAPS "BITSPIXEL", 12
    CAPS "PLANES", 14
    CAPS "NUMPENS", 18
    CAPS "NUMCOLORS", 24
    gdi GetDeviceCaps, [dc], 38
    and ax, 0x0100              ; what else it can do is the driver's own matter
    log "RC_PALETTE", ax
    CAPS "SIZEPALETTE", 104
    CAPS "NUMRESERVED", 106
    CAPS "COLORRES", 108
    SYSTEM_PALETTE "at the start"
    gdi PatBlt, [dc], 0, 0, 640, 480, dword 0x00ff0062 ; white
    ; 200 colours, the first 16 to be animated
    push ds
    pop es
    mov di, logical + 4
    xor cx, cx
.next:
    mov ax, cx
    stosb                       ; red
    mov al, 255
    sub al, cl
    stosb                       ; green
    mov al, 128
    stosb
    xor al, al
    cmp cx, 16
    jae .flag
    mov al, 1                   ; PC_RESERVED
.flag:
    stosb
    inc cx
    cmp cx, 200
    jb .next
    gdi CreatePalette, ds, word logical
    mov [palette], ax
    user SelectPalette, [dc], ax, 0
    user RealizePalette, [dc]
    log "RealizePalette", ax
    SYSTEM_PALETTE "with the program's palette"
    ; a stripe for each colour of the palette
    xor si, si
.stripe:
    push word 0x0100            ; PALETTEINDEX
    push si
    pop ax
    pop dx
    gdi CreateSolidBrush, dx, ax
    mov [brush], ax
    gdi SelectObject, [dc], ax
    mov [old], ax
    mov bx, si
    imul bx, 3
    add bx, 20
    gdi PatBlt, [dc], bx, 20, 3, 200, dword 0x00f00021
    gdi SelectObject, [dc], [old]
    gdi DeleteObject, [brush]
    inc si
    cmp si, 200
    jb .stripe
    TAKE_PICTURE 'before'
    ; the first 16 all become red
    mov cx, 16
    mov di, logical + 4
.red:
    mov dword [di], 0x010000ff
    add di, 4
    loop .red
    gdi AnimatePalette, [palette], 0, 16, ds, word logical + 4
    SYSTEM_PALETTE "after AnimatePalette"
    TAKE_PICTURE 'animated'
    gdi GetNearestPaletteIndex, [palette], dword 0x00808080
    log "GetNearestPaletteIndex", ax
    gdi GetSystemPaletteUse, [dc]
    log "GetSystemPaletteUse", ax
    ; another palette: in the background it gets what is left, in front all
    mov di, logical + 4
    mov cx, 200
.second:
    mov [di], cl
    mov byte [di + 1], 77
    mov [di + 2], cl
    mov byte [di + 3], 0
    add di, 4
    loop .second
    gdi CreatePalette, ds, word logical
    mov [palette2], ax
    user SelectPalette, [dc], ax, 1
    user RealizePalette, [dc]
    log "in the background", ax
    SYSTEM_PALETTE "with it behind the first"
    user SelectPalette, [dc], [palette2], 0
    user RealizePalette, [dc]
    log "in front", ax
    SYSTEM_PALETTE "with it in front"
    gdi SetSystemPaletteUse, [dc], 2 ; only black and white stay
    log "SetSystemPaletteUse", ax
    user RealizePalette, [dc]
    log " then", ax
    gdi GetDeviceCaps, [dc], 106
    log " NUMRESERVED", ax
    gdi SetSystemPaletteUse, [dc], 1
    note "end"
    user ExitWindows, dword 0, 0
log_entries:                    ; those that are not 0, eight in a line
    mov si, 0
.line:
    mov bx, si
    shl bx, 2
    add bx, entries
    logm " ", ds, bx, 32
    add si, 8
    cmp si, 256
    jb .line
    ret
SEGMENT_AGAIN 2
dc: dw 0
palette: dw 0
palette2: dw 0
brush: dw 0
old: dw 0
logical: dw 0x300, 200
    times 200 * 4 db 0
entries: times 1024 db 0
MODULE_END
