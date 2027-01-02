; SPDX-License-Identifier: GPL-2.0-or-later
; A library whose file ends in .EXE, as those for Windows 2 did. With SAYS, another number: for
; one of the same name that ends in .DLL.
%ifndef MODULE
    %define MODULE 'LIBEXE'
%endif
%ifndef SAYS
    %define SAYS 0x1111
%endif
%define LIBRARY
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
start:
    mov ax, 1
    retf
    EXPORT 1, 'WEP', wep
wep:
    mov ax, 1
    retf 2
    EXPORT 2, 'WHICH', which
which:
    mov ax, SAYS
    retf
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
MODULE_END
