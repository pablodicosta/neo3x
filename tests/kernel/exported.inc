; SPDX-License-Identifier: GPL-2.0-or-later
; The two ways in which an exported function begins: Windows replaces them with
; what loads the right data segment, by the flags of the export.
%macro BEGINS_WITH_PUSH 4       ; ordinal, name, label, flags
    EXPORT %1, %2, %3, %4
%3:
    push ds
    pop ax
    nop
    retf
%endmacro
%macro BEGINS_WITH_MOV 4
    EXPORT %1, %2, %3, %4
%3:
    mov ax, ds
    nop
    retf
%endmacro
