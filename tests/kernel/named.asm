; SPDX-License-Identifier: GPL-2.0-or-later
; Resources whose names are in a table of their own (type 15), as Windows 3.0's
; resource compiler made it.
%define MODULE 'NAMED'
%define RESOURCES
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%macro RESOURCE 4               ; label of the data, length, flags, id
    dw (PLACE(3) >> SHIFT) + ((%1 - resource_data) >> SHIFT), ((%2) + 15) >> SHIFT, %3, %4, 0, 0
%endmacro
section resources
    dw SHIFT
    dw 0x8000 | 10, 3           ; RCDATA
    dd 0
    RESOURCE data_1, 16, MOVEABLE | 0x20 | DISCARDABLE, 0x8001
    RESOURCE data_2, 16, MOVEABLE | 0x20 | DISCARDABLE, 0x8002
    RESOURCE data_3, 16, MOVEABLE | 0x20 | DISCARDABLE, direct
    dw 0x8000 | 300, 1
    dd 0
    RESOURCE data_4, 16, MOVEABLE | 0x20 | DISCARDABLE, 0x8005
    dw 0x8000 | 15, 1
    dd 0
    RESOURCE names, names_end - names, MOVEABLE | 0x20 | DISCARDABLE, 0x8001
    dw 0
direct: db 6, 'DIRECT'
    db 0
section resource_data start=PLACE(3) vstart=0
resource_data:
data_1: times 16 db '1'
data_2: times 16 db '2'
data_3: times 16 db '3'
data_4: times 16 db '4'
%macro ENTRY 4                  ; type, its name, id, its name
%%begin:
    dw %%end - %%begin, %1, %3
    db %2, 0, %4, 0
%%end:
%endmacro
names:
    ENTRY 10, '', 0x8001, 'FIRST'
    ENTRY 0x8000 | 10, '', 0x8002, 'SECOND'
    ENTRY 0x8000 | 300, 'MYTYPE', 0x8005, 'THIRD'
    ENTRY 10, '', 2, 'PLAIN'
    ENTRY 10, '', 0x8001, 'DIRECT'
    ENTRY 10, '', 0x8002, 'lower'
    ENTRY 300, 'OTHER', 0x8005, ''
    ENTRY 10, '', 0x8009, 'NOWHERE'
    dw 0
names_end:
    align 16, db 0
SEGMENT_AGAIN 1
%macro FIND 2                   ; name, type: texts
    TEXT %1
    mov si, last_text
    TEXT %2
    kernel FindResource, [instance], ds, si, ds, last_text
    log %strcat(%1, ' of type ', %2), ax
%endmacro
%macro FIND_IN 2                ; name, type as a number
    TEXT %1
    kernel FindResource, [instance], ds, last_text, dword %2
    log %strcat(%1, ' of type ', %str(%2)), ax
%endmacro
%macro FIND_NUMBER 2            ; number, type: text
    TEXT %2
    kernel FindResource, [instance], dword %1, ds, last_text
    log %strcat('number ', %str(%1), ' of type ', %2), ax
%endmacro
start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    FIND_IN 'FIRST', 10
    FIND_IN 'first', 10
    FIND_IN 'SECOND', 10
    FIND_IN 'PLAIN', 10
    FIND_IN 'DIRECT', 10
    FIND_IN 'LOWER', 10
    FIND_IN 'MISSING', 10
    FIND_IN 'NOWHERE', 10
    FIND_IN 'FIRST', 300
    FIND_IN 'THIRD', 300
    FIND_IN '#1', 10
    FIND 'FIRST', '#10'
    FIND 'THIRD', 'MYTYPE'
    FIND 'third', 'mytype'
    FIND '#5', 'MYTYPE'
    FIND 'THIRD', '#300'
    FIND 'THIRD', 'OTHER'
    FIND 'FIRST', 'MYTYPE'
    FIND_NUMBER 5, 'MYTYPE'
    FIND_NUMBER 5, 'OTHER'
    FIND_NUMBER 6, 'MYTYPE'
    kernel FindResource, [instance], dword 5, dword 300
    log 'by numbers', ax
    TEXT 'FIRST'
    kernel FindResource, [instance], ds, last_text, dword 10
    kernel LoadResource, [instance], ax
    kernel LockResource, ax
    mov es, dx
    mov bx, ax
    mov ax, [es:bx]
    log 'its data', ax
    note "end"
    mov ax, 0x4c00
    int 0x21
SEGMENT_AGAIN 2
instance: dw 0
MODULE_END
