; SPDX-License-Identifier: GPL-2.0-or-later
; A library whose start fails.
%define MODULE 'LIBBAD'
%define LIBRARY
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"
start:
    note "LIBBAD starts"
    xor ax, ax
    retf
    EXPORT 1, 'WEP', wep
wep:
    push bp
    mov bp, sp
    log "LIBBAD ends", word [bp + 6]
    pop bp
    mov ax, 1
    retf 2
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
MODULE_END
