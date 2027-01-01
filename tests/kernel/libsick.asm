; SPDX-License-Identifier: GPL-2.0-or-later
; A library whose WEP makes a mistake.
%define MODULE 'LIBSICK'
%define LIBRARY
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"
start:
    mov ax, 1
    retf
    EXPORT 1, 'WEP', wep
wep:
    note 'LIBSICK ends'
    xor ax, ax
    mov es, ax
    mov ax, [es:0]
    note '  it went on'
    mov ax, 1
    retf 2
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
MODULE_END
