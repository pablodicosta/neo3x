; SPDX-License-Identifier: GPL-2.0-or-later
; For programs that call the display driver themselves, as GDI does: the
; numbers of its functions, the blocks that it gets, and pictures of what it
; drew in a bitmap, as lines of the log. In the segment that has log.inc;
; `display_setup` comes first.
;
; The driver under test may keep its colour bitmaps in any form: the bitmaps
; are made as its GDIINFO says, and their pixels are asked for by the driver's
; own functions. The programs draw with colours that every driver has.
MODULE_REFERENCE DISPLAY, 'DISPLAY'

%macro display 1
    CALL_WITH DISPLAY, DISPLAY_%1
%endmacro
%macro display 2-*
    CALL_WITH DISPLAY, DISPLAY_%1, %{2:-1}
%endmacro
%define DISPLAY_BitBlt 1
%define DISPLAY_ColorInfo 2
%define DISPLAY_Control 3
%define DISPLAY_Disable 4
%define DISPLAY_Enable 5
%define DISPLAY_EnumDFonts 6
%define DISPLAY_EnumObj 7
%define DISPLAY_Output 8
%define DISPLAY_Pixel 9
%define DISPLAY_RealizeObject 10
%define DISPLAY_StrBlt 11
%define DISPLAY_ScanLR 12
%define DISPLAY_DeviceMode 13
%define DISPLAY_ExtTextOut 14
%define DISPLAY_GetCharWidth 15
%define DISPLAY_DeviceBitmap 16
%define DISPLAY_FastBorder 17
%define DISPLAY_SetAttribute 18
%define DISPLAY_DeviceBitmapBits 19
%define DISPLAY_CreateBitmap 20
%define DISPLAY_SetDIBitsToDevice 21
%define DISPLAY_SaveScreenBitmap 92
%define DISPLAY_Inquire 101
%define DISPLAY_SetCursor 102

; GDIINFO, PBITMAP, DRAWMODE: distances of what is used here
INFO_BITS equ 12
INFO_PLANES equ 14
BM_WIDTH equ 2
BM_HEIGHT equ 4
BM_WIDTH_BYTES equ 6
BM_PLANES equ 8
BM_BITS_PIXEL equ 9
BM_BITS equ 10
BM_WIDTH_PLANES equ 14
BM_SCAN_SEGMENT equ 24
BM_FILL_BYTES equ 26
BM_SIZE equ 32
DM_ROP2 equ 0
DM_BK_MODE equ 2
DM_BK_COLOR equ 4
DM_TEXT_COLOR equ 8
TRANSPARENT equ 1
OPAQUE equ 2

BLACK equ 0
WHITE equ 0xffffff

[section segment%[DATA_SEGMENT]]
gdi_info: times 110 db 0
draw_mode:
    dw 13, OPAQUE               ; copy
    dd 0, 0                     ; physical background and text colours
    dw 0, 0, 0, 0, 0, 0
    dd 0, 0                     ; the same as RGB
mono_bitmap: times BM_SIZE db 0 ; for the driver's idea of its colours
color_bitmap: times BM_SIZE db 0
picture_line: times 130 db 0
; The colours that every driver has, and their letters in a picture
known_colors:
    dd 0x000000, 0x000080, 0x008000, 0x008080, 0x800000, 0x800080, 0x808000, 0xc0c0c0
    dd 0x808080, 0x0000ff, 0x00ff00, 0x00ffff, 0xff0000, 0xff00ff, 0xffff00, 0xffffff
color_letters: db '.rgybmcs*RGYBMC#'
__?SECT?__

display_setup:
    display Enable, ds, word gdi_info, 1, 0, 0, 0, 0, 0, 0
    mov di, mono_bitmap
    mov ax, 8
    mov bx, 8
    mov dx, 0x0101
    call make_bitmap
    mov di, color_bitmap
    mov ax, 8
    mov bx, 8
    call make_color_bitmap
    ret

; DS:DI: the PBITMAP to fill in; AX, BX: width and height; with DL planes of DH
; bits a pixel. All pixels are 0.
make_color_bitmap:
    mov dh, [gdi_info + INFO_BITS]
    mov dl, [gdi_info + INFO_PLANES]
make_bitmap:
    pusha
    mov word [di], 0
    mov [di + BM_WIDTH], ax
    mov [di + BM_HEIGHT], bx
    mov [di + BM_PLANES], dx
    movzx cx, dh
    mul cx                      ; the bits of a line; the programs keep them below 64K
    add ax, 15
    shr ax, 4
    add ax, ax
    mov [di + BM_WIDTH_BYTES], ax
    mul bx
    mov [di + BM_WIDTH_PLANES], ax
    mov [di + BM_WIDTH_PLANES + 2], dx
    movzx cx, byte [di + BM_PLANES]
    mul cx
    kernel GlobalAlloc, 0x42, 0, ax
    kernel GlobalLock, ax
    mov [di + BM_BITS], ax
    mov [di + BM_BITS + 2], dx
    popa
    ret

free_bitmap:                    ; DS:DI
    pusha
    kernel GlobalHandle, word [di + BM_BITS + 2]
    push ax
    kernel GlobalUnlock, ax
    CALL_IMPORT KERNEL, KERNEL_GlobalFree
    popa
    ret

; DX:AX: the physical colour for the RGB in DX:AX, on the bitmap DS:DI
physical_color:
    push bx
    push cx
    push es
    sub sp, 4
    mov bx, sp
    display ColorInfo, ds, di, dx, ax, ss, bx
    pop ax
    pop dx
    pop es
    pop cx
    pop bx
    ret

; Sets the background and text colours of draw_mode, for the bitmap DS:DI.
%macro SET_COLORS 2             ; background, text
    mov dword [draw_mode + 24], %1
    mov dword [draw_mode + 28], %2
    call set_colors
%endmacro
set_colors:
    pusha
    mov ax, [draw_mode + 24]
    mov dx, [draw_mode + 26]
    call physical_color
    mov [draw_mode + DM_BK_COLOR], ax
    mov [draw_mode + DM_BK_COLOR + 2], dx
    mov ax, [draw_mode + 28]
    mov dx, [draw_mode + 30]
    call physical_color
    mov [draw_mode + DM_TEXT_COLOR], ax
    mov [draw_mode + DM_TEXT_COLOR + 2], dx
    popa
    ret

; Writes a pixel into the bitmap DS:DI: BX, CX its place, EAX its RGB
set_pixel:
    pusha
    mov dx, ax
    shr eax, 16
    xchg ax, dx
    call physical_color
    display Pixel, ds, di, bx, cx, dx, ax, ds, word plain_mode
    popa
    ret
[section segment%[DATA_SEGMENT]]
plain_mode:
    dw 13, OPAQUE
    times 28 db 0
__?SECT?__

; The letter in AL for the pixel at BX, CX of the bitmap DS:DI; '?' for a colour
; that not every driver has
pixel_letter:
    push bx
    push cx
    push dx
    push si
    push es
    display Pixel, ds, di, bx, cx, 0, 0, 0, 0
    display ColorInfo, ds, di, dx, ax, 0, 0
    shl edx, 16
    mov dx, ax
    and edx, 0xffffff
    xor si, si
.next:
    cmp edx, [known_colors + si]
    je .found
    add si, 4
    cmp si, 64
    jb .next
    mov al, '?'
    jmp .done
.found:
    shr si, 2
    mov al, [color_letters + si]
.done:
    pop es
    pop si
    pop dx
    pop cx
    pop bx
    ret

; The bytes of the monochrome bitmap DS:DI in the log, line by line
show_bits:
    pusha
    les si, [di + BM_BITS]
    mov cx, [di + BM_HEIGHT]
.row:
    logm "  ", es, si, word [di + BM_WIDTH_BYTES]
    add si, [di + BM_WIDTH_BYTES]
    loop .row
    popa
    ret

; Fills the bits of the bitmap DS:DI, all with the byte AL or, with fill_noise,
; with something that has no order.
fill_bits:
    pusha
    push ax
    call bitmap_bytes
    pop ax
    cld
    rep stosb
    popa
    ret
fill_noise:                     ; AX: the start
    pusha
    push ax
    call bitmap_bytes
    pop ax
.next:
    imul ax, 25173
    add ax, 13849
    mov [es:di], ah
    inc di
    loop .next
    popa
    ret
bitmap_bytes:                   ; ES:DI the bits of DS:DI, CX how many bytes
    mov ax, [di + BM_WIDTH_PLANES]
    movzx cx, byte [di + BM_PLANES]
    mul cx
    mov cx, ax
    les di, [di + BM_BITS]
    ret

; A picture of the bitmap DS:DI in the log, up to 128 pixels wide
show_picture:
    pusha
    xor cx, cx
.row:
    xor bx, bx
.pixel:
    call pixel_letter
    mov [picture_line + bx], al
    inc bx
    cmp bx, [di + BM_WIDTH]
    jb .pixel
    mov byte [picture_line + bx], 0
    logs " ", ds, word picture_line
    inc cx
    cmp cx, [di + BM_HEIGHT]
    jb .row
    popa
    ret
