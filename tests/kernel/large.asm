; SPDX-License-Identifier: GPL-2.0-or-later
; Resources of more than 64 KB, which need two selectors: one that can be thrown out gets its
; memory only when it is locked, and again after it was thrown out. What is its handle then?
%define MODULE 'LARGE'
%define RESOURCES
%define SEGMENT_ROOM 0x40000
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
SIZE equ 70000

%macro RESOURCE 4               ; label of the data, length, flags, id
    dw (PLACE(3) >> SHIFT) + ((%1 - resource_data) >> SHIFT), ((%2) + 15) >> SHIFT, %3, %4, 0, 0
%endmacro
section resources
    dw SHIFT
    dw 0x8000 | 10, 2           ; RCDATA
    dd 0
    RESOURCE data_1, SIZE, MOVEABLE | 0x20 | DISCARDABLE, 0x8001
    RESOURCE data_2, SIZE, MOVEABLE | 0x20, 0x8002
    dw 0
    db 0
section resource_data start=PLACE(3) vstart=0
resource_data:
data_1: db 'first'
    times SIZE - 5 db 0x11
    align 16, db 0
data_2: db 'other'
    times SIZE - 5 db 0x22
    align 16, db 0
SEGMENT_AGAIN 1

; A handle as what it is: the one that LoadResource gave first, the one in the entry now, or the
; one of the last pointer
%macro WHICH 2                  ; title, register
    push %2
    call which
    log %1, ax
%endmacro
%macro STATE 1                  ; of the handle
    kernel GlobalSize, [%1]
    logd '      size', dx, ax
    kernel GlobalFlags, [%1]
    log '      flags', ax
%endmacro
%macro LOCK_IT 0
    kernel LockResource, [given]
    mov [pointer], ax
    mov [pointer + 2], dx
    WHICH '    LockResource: selector', dx
    log '      offset', word [pointer]
    call look
    call show_entry
%endmacro
%macro TRY_ONE 1                ; its number
    note %strcat('resource ', %str(%1))
    mov dword [pointer], 0
    kernel FindResource, [instance], dword %1, dword 10
    mov [found], ax
    kernel LoadResource, [instance], [found]
    mov [given], ax
    note '    LoadResource'
    STATE given
    call show_entry
    LOCK_IT
    kernel LoadResource, [instance], [found]
    WHICH '    LoadResource again', ax
    kernel GlobalUnlock, [given]
    kernel GlobalReAlloc, [given], dword 0, 2
    WHICH '    GlobalDiscard', ax
    STATE given
    call show_entry
    LOCK_IT
    kernel GlobalUnlock, [given]
    kernel FreeResource, [given]
    WHICH '    FreeResource', ax
    kernel FreeResource, [given]
    WHICH '    FreeResource again', ax
    STATE given
    call show_entry
%endmacro

start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    kernel GetModuleHandle, 0, [instance]
    mov [module], ax
    TRY_ONE 1
    TRY_ONE 2
    note 'GlobalFree of a resource'
    kernel LoadResource, [instance], [found]
    mov [given], ax
    kernel GlobalFree, [given]
    WHICH '    GlobalFree', ax
    call show_entry
    kernel GlobalAlloc, 2, dword 100 ; gets its handle, if that is free
    mov [other], ax
    WHICH '    a new block', ax
    kernel LoadResource, [instance], [found]
    WHICH '    LoadResource again', ax
    call show_entry
    kernel FreeResource, [given]
    WHICH '    FreeResource', ax
    kernel GlobalSize, [other]
    logd '    size of the new block', dx, ax
    note 'GlobalReAlloc of an empty block'
    kernel GlobalAlloc, 0x0102, dword 0
    mov [given], ax
    kernel GlobalReAlloc, [given], dword 70000, 2
    WHICH '    it', ax
    note 'GlobalReAlloc of a small one'
    kernel GlobalAlloc, 2, dword 100
    mov [given], ax
    kernel GlobalReAlloc, [given], dword 70000, 2
    WHICH '    it', ax
    note 'GlobalReAlloc of a large one that was thrown out'
    kernel GlobalAlloc, 0x0102, dword 70000
    mov [given], ax
    kernel GlobalReAlloc, [given], dword 0, 2
    WHICH '    GlobalDiscard', ax
    mov si, [given]
    or si, 1
    add si, 8
    xor eax, eax
    lar ax, si
    setz al
    mov ah, 0
    log '    its second selector is there', ax
    kernel GlobalReAlloc, [given], dword 70000, 2
    WHICH '    to the same size', ax
    kernel GlobalReAlloc, [given], dword 0, 2
    kernel GlobalReAlloc, [given], dword 100, 2
    WHICH '    to a small one', ax
    note 'end'
    mov ax, 0x4c00
    int 0x21

which:                          ; 0: 0, 1: the first handle, 2: another one. Bit 0 does not count
    push bp
    mov bp, sp
    push dx
    mov dx, [bp + 4]
    xor ax, ax
    test dx, dx
    jz .done
    inc ax
    xor dx, [given]
    and dx, 0xfffe
    jz .done
    inc ax
.done:
    pop dx
    pop bp
    ret 2
show_entry:
    mov es, [module]
    mov bx, [found]
    mov ax, [es:bx + 4]
    and ax, 0x1077
    log '      entry: flags', ax
    WHICH '      entry: handle', word [es:bx + 8]
    log '      entry: used', word [es:bx + 10]
    ret
look:                           ; the first bytes, and one behind 64 KB by the next selector
    cmp word [pointer + 2], 0
    je .none
    les bx, [pointer]
    logm '      it begins', es, bx, 5
    mov ax, es
    add ax, 8
    mov es, ax
    lsl cx, ax
    jnz .none
    log '      the next selector reaches to', cx
    logm '      there', es, 0, 1
.none:
    ret
SEGMENT_AGAIN 2
instance: dw 0
module: dw 0
found: dw 0
given: dw 0
pointer: dd 0
other: dw 0
MODULE_END
