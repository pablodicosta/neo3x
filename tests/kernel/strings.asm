; SPDX-License-Identifier: GPL-2.0-or-later
; KERNEL's small functions: strings, atoms, memory copies, pointer checks,
; Catch and Throw, switching the stack.
%define MODULE 'STRINGS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

; A far pointer in DX:AX, less the buffer; "none" shows as FFFF:0.
%macro log_pointer 1
    sub ax, buffer
    mov bx, ds
    sub dx, bx
    logd %1, dx, ax
%endmacro
%macro ADD_ATOM 2               ; variable, name
    TEXT %2
    kernel AddAtom, ds, last_text
    mov [%1], ax
    log %strcat('AddAtom ', %2), ax
%endmacro
%macro FIND_ATOM 1
    TEXT %1
    kernel FindAtom, ds, last_text
    log %strcat('FindAtom ', %1), ax
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0

    ; Strings
    TEXT 'Windows'
    kernel lstrcpy, ds, word buffer, ds, last_text
    log_pointer "lstrcpy"
    TEXT ' 3.1'
    kernel lstrcat, ds, word buffer, ds, last_text
    log_pointer "lstrcat"
    logs "buffer", ds, word buffer
    kernel lstrlen, ds, word buffer
    log "lstrlen", ax
    kernel lstrcpyn, ds, word other, ds, word buffer, 5
    logs "lstrcpyn of 5", ds, word other
    kernel lstrcpyn, ds, word other, ds, word buffer, 1
    logs "lstrcpyn of 1", ds, word other
    kernel AnsiUpperK, ds, word buffer
    logs "AnsiUpper", ds, word buffer
    kernel AnsiLowerK, ds, word buffer
    logs "AnsiLower", ds, word buffer
    kernel AnsiUpperK, 0, 'q'
    logd "AnsiUpper of a letter", dx, ax
    kernel AnsiUpperK, 0, 0xe9
    logd "AnsiUpper of E9h", dx, ax
    kernel AnsiLowerK, 0, 0xc9
    logd "AnsiLower of C9h", dx, ax
    kernel AnsiUpperK, 0, 0xdf
    logd "AnsiUpper of DFh", dx, ax
    kernel AnsiUpperK, 0, 0xf7
    logd "AnsiUpper of F7h", dx, ax
    kernel AnsiUpperK, 0, 0xff
    logd "AnsiUpper of FFh", dx, ax
    kernel AnsiNextK, ds, word buffer
    log_pointer "AnsiNext"
    kernel AnsiNextK, ds, word buffer + 11
    log_pointer "AnsiNext at the end"
    kernel AnsiPrevK, ds, word buffer, ds, word buffer + 3
    log_pointer "AnsiPrev"
    kernel AnsiPrevK, ds, word buffer, ds, word buffer
    log_pointer "AnsiPrev at the start"
%macro COMPARE 2
    TEXT %1
    mov si, last_text
    TEXT %2
    kernel lstrcmpK, ds, si, ds, last_text
    log %strcat('lstrcmp ', %1, ' ', %2), ax
%endmacro
    COMPARE 'a', 'a'
    COMPARE 'a', 'A'
    COMPARE 'a', 'b'
    COMPARE 'b', 'A'
    COMPARE 'ab', 'a'
    COMPARE 'a', 'ab'
    COMPARE '_', 'a'
    kernel IsDBCSLeadByte, 0x81
    log "IsDBCSLeadByte", ax

    ; Atoms
    log "atom table", word [8]
    ADD_ATOM one, 'First'
    mov ax, [8]
    test ax, ax
    setnz al
    mov ah, 0
    log "atom table made", ax
    mov bx, [8]
    log "its size", word [bx]
    kernel LocalSize, [8]
    log "its block", ax
    ADD_ATOM two, 'Second'
    ADD_ATOM three, 'FIRST'
    mov ax, [three]
    sub ax, [one]
    log "the same atom", ax
    mov bx, [one]
    shl bx, 2
    logm "its entry", ds, bx, 12
    kernel GetAtomHandle, [one]
    sub ax, bx
    log "GetAtomHandle", ax
    FIND_ATOM 'first'
    FIND_ATOM 'third'
    kernel GetAtomName, [one], ds, word buffer, 100
    log "GetAtomName", ax
    logs "name", ds, word buffer
    kernel GetAtomName, [two], ds, word buffer, 4
    log "with room for 4", ax
    logs "name", ds, word buffer
    kernel DeleteAtom, [one]
    log "DeleteAtom", ax
    FIND_ATOM 'first'
    kernel DeleteAtom, [one]
    log "DeleteAtom", ax
    FIND_ATOM 'first'
    ADD_ATOM three, '#123'
    ADD_ATOM three, '#70000'
    ADD_ATOM three, '#'
    ADD_ATOM three, '#49152'
    ADD_ATOM three, ''
    kernel AddAtom, 0, 1234
    log "AddAtom of an integer", ax
    kernel AddAtom, 0, 0xc000
    log "AddAtom of C000h", ax
    kernel GetAtomName, 1234, ds, word buffer, 100
    log "GetAtomName", ax
    logs "name", ds, word buffer
    kernel DeleteAtom, 1234
    log "DeleteAtom", ax
    kernel GetAtomHandle, 1234
    log "GetAtomHandle", ax
    kernel InitAtomTable, 11
    sub ax, [8]
    log "InitAtomTable when there is one", ax
    mov bx, [8]
    log "its size", word [bx]
    ; the bucket of a name
    mov cx, 0
    mov si, 2
.bucket:
    cmp word [bx + si], 0
    jne .found
    add si, 2
    inc cx
    cmp cx, 37
    jb .bucket
.found:
    log "bucket of Second", cx

    ; Copies and pointer checks
    kernel hmemcpy, ds, word other, ds, word buffer, dword 5
    logm "hmemcpy", ds, word other, 6
%macro CHECK 2+
    kernel %1
    log %2, ax
%endmacro
    kernel IsBadReadPtr, ds, word 0, 100
    log "IsBadReadPtr", ax
    kernel IsBadReadPtr, ds, word 0xfff0, 100
    log "IsBadReadPtr past the end", ax
    kernel IsBadReadPtr, dword 0, 1
    log "IsBadReadPtr of no pointer", ax
    kernel IsBadReadPtr, dword 0, 0
    log "of 0 bytes", ax
    kernel IsBadWritePtr, ds, word 0, 100
    log "IsBadWritePtr", ax
    kernel IsBadWritePtr, cs, word 0, 100
    log "IsBadWritePtr of code", ax
    kernel IsBadCodePtr, cs, word start
    log "IsBadCodePtr", ax
    kernel IsBadCodePtr, ds, word 0
    log "IsBadCodePtr of data", ax
    mov dword [buffer], 'abc'
    kernel IsBadStringPtr, ds, word buffer, 3
    log "IsBadStringPtr of 3", ax
    kernel IsBadStringPtr, ds, word buffer, 4
    log "IsBadStringPtr of 4", ax
    kernel IsBadStringPtr, dword 0, 4
    log "IsBadStringPtr of no pointer", ax
    kernel IsBadHugeReadPtr, ds, word 0, dword 100
    log "IsBadHugeReadPtr", ax
    kernel IsBadHugeReadPtr, ds, word 0, dword 0x20000
    log "IsBadHugeReadPtr of 128 KB", ax
    kernel IsBadHugeWritePtr, ds, word 0, dword 100
    log "IsBadHugeWritePtr", ax

    ; Catch and Throw
    mov si, 0x1111
    mov di, 0x2222
    mov [saved_sp], sp
    kernel Catch, ds, word catch_buffer
    test ax, ax
    jnz .thrown
    log "Catch", ax
    log "SI", si
    call deeper
    note "not here"
.thrown:
    log "Throw gives", ax
    log "SI", si
    log "DI", di
    mov ax, sp
    sub ax, [saved_sp]
    log "SP", ax

    ; Another stack: the frame of the function that asks goes along
    push bp
    mov bp, sp
    sub sp, 4
    mov word [bp - 2], 0x5678
    mov word [bp - 4], 0x9abc
    mov [saved_sp], sp
    mov [saved_bp], bp
    mov ax, [0x0a]
    mov [saved_sp + 2], ax
    kernel SwitchStackTo, ds, word new_stack.end - 2, word new_stack
    mov ax, sp
    sub ax, new_stack.end - 2
    log "SwitchStackTo SP", ax
    mov ax, bp
    sub ax, new_stack.end - 2
    log "BP", ax
    log "[BP]", word [bp]
    log "[BP - 2]", word [bp - 2]
    log "[BP - 4]", word [bp - 4]
    mov ax, ss
    mov bx, ds
    sub ax, bx
    log "SS", ax
    mov ax, [saved_sp]
    sub ax, [2]
    log "SP less word 2", ax
    mov ax, ss
    sub ax, [4]
    log "SS less word 4", ax
    mov ax, [0x0a]
    sub ax, new_stack
    log "word 0Ah", ax
    mov ax, [0x0c]
    sub ax, new_stack.end - 2
    log "word 0Ch", ax
    mov ax, [0x0e]
    sub ax, new_stack.end - 2
    log "word 0Eh", ax
    kernel SwitchStackBack
    mov ax, sp
    sub ax, [saved_sp]
    log "SwitchStackBack SP", ax
    mov ax, bp
    sub ax, [saved_bp]
    log "BP", ax
    log "[BP - 2]", word [bp - 2]
    mov ax, [0x0a]
    sub ax, [saved_sp + 2]
    log "word 0Ah", ax
    log "word 2", word [2]
    log "word 4", word [4]
    mov sp, bp
    pop bp

    ; The rest
    kernel SetErrorMode, 1
    log "SetErrorMode", ax
    kernel SetErrorMode, 0x8000
    log "SetErrorMode", ax
    kernel SetErrorMode, 0
    log "SetErrorMode", ax
    kernel SetHandleCount, 10
    log "SetHandleCount(10)", ax
    kernel SetHandleCount, 40
    log "SetHandleCount(40)", ax
    kernel SetHandleCount, 30
    log "SetHandleCount(30)", ax
    kernel GetDriveType, 2
    log "GetDriveType of C:", ax
    kernel GetDriveType, 20
    log "GetDriveType of U:", ax
    kernel GetTempDrive, 0
    log "GetTempDrive", ax
    kernel GetCurrentTask
    kernel IsWinOldApTask, ax
    log "IsWinOldApTask", ax
    kernel GetCurPID, dword 0
    logd "GetCurPID", dx, ax
    kernel GetAppCompatFlags, 0
    logd "GetAppCompatFlags", dx, ax
    kernel GetFreeSpace, 0
    test dx, dx
    setnz al
    mov ah, 0
    log "GetFreeSpace over 64 KB", ax
    kernel LongPtrAdd, dword 0, dword 5
    logd "LongPtrAdd of no pointer", dx, ax
    kernel AllocSelector, ds
    mov si, ax
    kernel SetSelectorBase, si, dword 0x10000
    kernel LongPtrAdd, si, word 0x1234, dword 0x10
    sub dx, si
    logd "LongPtrAdd", dx, ax
    kernel GetSelectorBase, si
    logd "base after it", dx, ax
    kernel SetSelectorLimit, si, dword 0xfffff ; its end goes beyond the 64 MB that neo3x has
    kernel SetSelectorBase, si, dword 0x3f80000
    kernel LongPtrAdd, si, word 0, dword 0x10000
    sub dx, si
    logd "LongPtrAdd near the end", dx, ax
    kernel GetSelectorBase, si
    logd "base after it", dx, ax
    kernel FreeSelector, si
    note "end"
    mov ax, 0x4c00
    int 0x21

deeper:
    push word 1
    push word 2
    xor si, si
    xor di, di
    kernel Throw, ds, word catch_buffer, 77

SEGMENT_AGAIN 2
one: dw 0
two: dw 0
three: dw 0
saved_sp: dw 0, 0
saved_bp: dw 0
buffer: times 100 db 0
other: times 20 db 0
catch_buffer: times 9 dw 0
    align 2
new_stack: times 1500 db 0xee
.end:
MODULE_END
