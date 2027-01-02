; SPDX-License-Identifier: GPL-2.0-or-later
; Builds a 16-bit Windows program or library (an NE file) with nasm alone:
;   nasm -f bin -o MEMORY.EXE memory.asm
;
;   %define MODULE 'MEMORY'     the module's name
;   %define LIBRARY             a library; without it a program
;   %define DATA_SEGMENT 2      the automatic data segment, 0 for none
;   %define START_SEGMENT 1     where `start` is (default 1); 0 for none
;   %define STACK_SIZE, HEAP_SIZE
;   %define STACK_SEGMENT, STACK_POINTER   where the stack begins (default: DATA_SEGMENT, and 0: above the data)
;   %define SEGMENT_ROOM        how much of the file each segment gets (default 8 KB)
;   %define SELF_LOADING        a program whose first segment has its own loader
;   %include "ne.inc"
;   MODULE_REFERENCE LIB2, 'LIBTWO'   other modules than KERNEL to import from
;   SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
;     EXPORT 1, 'NAME', label         in ascending order, inside its segment
;   SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
;   SEGMENT_AGAIN 1                   goes on with a segment
;   MODULE_END                        last line
bits 16
cpu 386

; Segment flags
CODE        equ 0
DATA        equ 1
MOVEABLE    equ 0x10
SHARED      equ 0x20
PRELOAD     equ 0x40
RING3       equ 0xc00       ; every segment of a real linker has it
DISCARDABLE equ 0x1000

%ifndef STACK_SIZE
  %ifdef LIBRARY
    %define STACK_SIZE 0
  %else
    %define STACK_SIZE 0x1000
  %endif
%endif
%ifndef HEAP_SIZE
  %define HEAP_SIZE 0x400
%endif
%ifndef DATA_SEGMENT
  %define DATA_SEGMENT 2
%endif
%ifndef STACK_SEGMENT
  %define STACK_SEGMENT DATA_SEGMENT
%endif
%ifndef STACK_POINTER
  %define STACK_POINTER 0
%endif
%ifndef START_SEGMENT
  %define START_SEGMENT 1
%endif

%ifndef SEGMENT_ROOM
  %define SEGMENT_ROOM 0x2000
%endif

; Where the parts are in the file. Segments and resource data have SEGMENT_ROOM each.
SHIFT equ 4
HEADER          equ 0x40
SEGMENT_TABLE   equ 0x80
RESOURCE_TABLE  equ 0x100
RESIDENT_NAMES  equ 0x280
MODULE_TABLE    equ 0x340
IMPORTED_NAMES  equ 0x360
ENTRY_TABLE     equ 0x440
NON_RESIDENT    equ 0x700
%define PLACE(n) (0x800 + ((n) - 1) * SEGMENT_ROOM)

section mz start=0
    db 'MZ'
    dw 0, 1, 0, 4, 0, 0xffff, 0, 0xb8, 0, 0, 0
    dw 0x40                     ; a new-style program: Windows looks for this
    times 0x3c - 0x1a db 0
    dd HEADER
section ne start=HEADER
section segments start=SEGMENT_TABLE
section resources start=RESOURCE_TABLE vstart=0
section resident start=RESIDENT_NAMES
    db %strlen(MODULE), MODULE
    dw 0
section modules start=MODULE_TABLE
section imported start=IMPORTED_NAMES vstart=0
    db 0
section entries start=ENTRY_TABLE
entries_begin:
section nonresident start=NON_RESIDENT
nonresident_begin:
    db 4, 'test'
    dw 0
    db 0
nonresident_end:

%assign segment_count 0
%assign module_count 0
%assign export_count 0

%macro MODULE_REFERENCE 2   ; symbol, name
    %assign module_count module_count + 1
    %assign %1 module_count
    [section imported]
    %%name: db %strlen(%2), %2
    [section modules]
        dw %%name
    __?SECT?__
%endmacro
MODULE_REFERENCE KERNEL, 'KERNEL'

%macro SEGMENT_BEGIN 2-3 0  ; number, flags, room in memory if that is more
    %assign segment_count segment_count + 1
    %if %1 != segment_count
        %error segments must be numbered in order
    %endif
    %assign segment %1
    section relocations%[segment] follows=segment%[segment] align=1 vstart=0
        dw (relocations_end%[segment] - relocations_begin%[segment]) / 8
    relocations_begin%[segment]:
    section segments
        dw PLACE(%1) >> SHIFT
        dw segment_end%[segment] - segment_begin%[segment]
        dw (%2) | RING3 | (((relocations_end%[segment] - relocations_begin%[segment]) != 0) * 0x100)
        dw (%3) + ((%3) == 0) * (segment_end%[segment] - segment_begin%[segment])
    section segment%[segment] start=PLACE(%1) vstart=0
    segment_begin%[segment]:
%endmacro

%macro SEGMENT_AGAIN 1
    %assign segment %1
    section segment%[segment]
%endmacro

%macro RELOCATION 5         ; address type, target type, offset, two words
    [section relocations%[segment]]
        db %1, %2
        dw %3, %4, %5
    __?SECT?__
%endmacro

; A far call of an import by its ordinal, or of a label in another segment.
%macro CALL_IMPORT 2        ; module, ordinal
    db 0x9a
    %%at: dw 0xffff, 0
    RELOCATION 3, 1, %%at, %1, %2
%endmacro
%macro CALL_SEGMENT 2       ; segment, label
    db 0x9a
    %%at: dw 0xffff, 0
    RELOCATION 3, 0, %%at, %1, %2
%endmacro
; By its name, which is stored in the module's table of imported names.
%macro CALL_IMPORT_NAME 2   ; module, name
    [section imported]
    %%name: db %strlen(%2), %2
    __?SECT?__
    db 0x9a
    %%at: dw 0xffff, 0
    RELOCATION 3, 2, %%at, %1, %%name
%endmacro
; A label in another segment, by the number under which it is exported.
%macro CALL_ENTRY 1         ; ordinal
    db 0x9a
    %%at: dw 0xffff, 0
    RELOCATION 3, 0, %%at, 0xff, %1
%endmacro
; MOV reg, selector of a segment of this module / MOV reg, a constant export
%macro MOV_SEGMENT 2        ; register, segment
    mov %1, 0xffff
    %%after:
    RELOCATION 2, 0, %%after - 2, %2, 0
%endmacro
%macro MOV_IMPORT 3         ; register, module, ordinal
    mov %1, 0xffff
    %%after:
    RELOCATION 5, 1, %%after - 2, %2, %3
%endmacro

%macro EXPORT 3-4 3         ; ordinal, name, label, flags (1 exported, 2 the module's own data)
    %rep 8                  ; the ordinals that nobody has, up to 255 at once
        %assign %%unused %1 - 1 - export_count
        %if %%unused > 0
            %if %%unused > 255
                %assign %%unused 255
            %endif
            [section entries]
                db %%unused, 0
            %assign export_count export_count + %%unused
        %endif
    %endrep
    %assign export_count export_count + 1
    [section entries]
        db 1, 0xff, %4, 0xcd, 0x3f, segment
        dw %3
    [section resident]
        db %strlen(%2), %2
        dw %1
    __?SECT?__
%endmacro

; A string in the data segment; `last_text` is its address.
%macro TEXT 1+
    [section segment%[DATA_SEGMENT]]
    %%text: db %1, 0
    __?SECT?__
    %define last_text word %%text
%endmacro

; Pushes the arguments and calls a function of a module by its number.
%macro CALL_WITH 2-*            ; module, ordinal, argument, ...
    %xdefine %%module %1
    %xdefine %%ordinal %2
    %rotate 1
    %rep %0 - 2
        %rotate 1
        push %1
    %endrep
    CALL_IMPORT %%module, %%ordinal
%endmacro
; `kernel Function, argument, ...`; drivers.inc has the same for the drivers.
%macro kernel 1
    CALL_WITH KERNEL, KERNEL_%1
%endmacro
%macro kernel 2-*
    CALL_WITH KERNEL, KERNEL_%1, %{2:-1}
%endmacro

%macro MODULE_END 0
    %assign i 1
    %rep segment_count
        section segment%[i]
        segment_end%[i]:
        section relocations%[i]
        relocations_end%[i]:
        %assign i i + 1
    %endrep
    section entries
        db 0
    entries_end:
    section resident
        db 0
    section ne
        db 'NE', 5, 60
        dw ENTRY_TABLE - HEADER, entries_end - entries_begin
        dd 0
    %ifdef LIBRARY
        dw 0x8300 | (DATA_SEGMENT != 0)
    %elifdef SELF_LOADING
        dw 0x0302 | 0x0800
    %else
        dw 0x0302
    %endif
        dw DATA_SEGMENT
        dw HEAP_SIZE, STACK_SIZE
    %if START_SEGMENT
        dw start, START_SEGMENT
    %else
        dw 0, 0
    %endif
    %ifdef LIBRARY
        dw 0, 0
    %else
        dw STACK_POINTER, STACK_SEGMENT
    %endif
        dw segment_count, module_count, nonresident_end - nonresident_begin
        dw SEGMENT_TABLE - HEADER
    %ifdef RESOURCES
        dw RESOURCE_TABLE - HEADER
    %else
        dw RESIDENT_NAMES - HEADER  ; an empty table
    %endif
        dw RESIDENT_NAMES - HEADER
        dw MODULE_TABLE - HEADER, IMPORTED_NAMES - HEADER
        dd NON_RESIDENT
        dw export_count, SHIFT, 0
    %ifdef FOR_WINDOWS_2           ; marked as ready for 3.0, or the user is warned
        db 2, 2
        dw 0, 0, 0, 0x0203
    %else
        db 2, 0
        dw 0, 0, 0, 0x030a
    %endif
%endmacro
