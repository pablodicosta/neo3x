; SPDX-License-Identifier: GPL-2.0-or-later
; A fixture is a flat file: a table of its segments, then the segments. The
; loader (test_cpu.cpp) gives segment n the selector SEG(n).
;   dw number of segments
;   for each: dw offset in the file, size, flags
bits 16
FIRST_SLOT equ 32
%define SEG(n) (((FIRST_SLOT + (n)) << 3) | 7)
DATA   equ 0        ; writable data
CODE   equ 1
ABSENT equ 2        ; not present: the host supplies it when it is touched

; Calls the C++ function with this number, as an import of KERNEL would.
%macro STUB 1
    int 0xe0
    dw %1
%endmacro
; The numbers test_cpu.cpp gives its functions
FN_SUM      equ 1   ; long Sum(word a, long b, word c)
FN_CALLBACK equ 2   ; word Callback(void far *function, word value): calls it
FN_NOTHING  equ 3   ; void Nothing(void)
%define EXIT int 0x20 ; ends the fixture
