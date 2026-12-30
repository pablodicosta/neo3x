; SPDX-License-Identifier: GPL-2.0-or-later
; The local heap: its layout, which USER, GDI and programs read themselves
; (docs/KERNEL.md), and KERNEL's functions for it.
%define MODULE 'LOCAL'
%define HEAP_SIZE 0x400
%include "ne.inc"
%include "kernel.inc"
FIXED_BLOCK    equ 0
MOVEABLE_BLOCK equ 2
ZEROED         equ 0x40
MODIFY         equ 0x80
CAN_DISCARD    equ 0xf00
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"

; An address in the heap, less that of the heap's description.
%macro log_near 2
    mov ax, %2
    sub ax, [6]
    log %1, ax
%endmacro
%macro ALLOCATE 3               ; variable, flags, size
    kernel LocalAlloc, %2, %3
    mov [%1], ax
    log_near %str(%1 of %3 bytes), ax
%endmacro

; Walks the heap: for each block its distance from the description, type and
; size, with a moveable block's handle.
walk:
    pusha
    mov bx, [6]
    mov si, [bx + 6]
    mov cx, 40
.next:
    mov ax, si
    sub ax, [6]
    log "block", ax
    mov ax, [si]
    mov dx, [si + 2]
    and ax, 3
    sub dx, si
    log " type", ax
    log " length", dx
    test al, 2
    jz .fixed
    mov ax, [si + 4]
    sub ax, [6]
    log " handle", ax
.fixed:
    mov bx, [6]
    cmp si, [bx + 10]
    je .done
    mov si, [si + 2]
    loop .next
    note "too many blocks"
.done:
    log "blocks", word [bx + 4]
    popa
    ret

%macro WHOLE_BLOCK 2-3 0        ; its size, the heap's, and where it begins
    kernel GlobalAlloc, MOVEABLE_BLOCK | ZEROED, dword %1
    mov es, ax
    kernel GlobalLock, ax
    mov [heap], dx
    kernel LocalInit, [heap], %3, %2
    log %strcat("LocalInit in a block of ", %str(%1), " for ", %str(%2), " from ", %str(%3)), ax
    push ds
    mov ds, [heap]
    call use_whole_block
    pop ds
%endmacro
use_whole_block:
    test ax, ax
    jnz .made
    ret
.made:
    log " its description", word [6]
    mov si, [6]
    log " its first block", word [si + 6]
    log " its last block", word [si + 10]
    kernel LocalAlloc, FIXED_BLOCK | ZEROED, 0x14
    log " LocalAlloc", ax
    kernel LocalAlloc, FIXED_BLOCK | ZEROED, 0x50
    log " LocalAlloc", ax
    kernel GlobalSize, ds
    log " size of the segment", ax
    call walk
    ret

start:
    kernel InitTask
    kernel WaitEvent, 0

    ; The description of the heap
    mov si, [6]
    mov ax, si
    and ax, 3
    log "description & 3", ax
    kernel GlobalSize, ds
    sub ax, si
    log "segment after the description", ax
    log "check", word [si]
    log "frozen", word [si + 2]
    log "count", word [si + 4]
    log_near "first", [si + 6]
    log "first, high word", word [si + 8]
    log_near "last", [si + 10]
    log "last, high word", word [si + 12]
    log "0Eh", word [si + 0x0e]
    logd "10h", word [si + 0x12], word [si + 0x10]
    log "handle table", word [si + 0x14]
    log "free handle", word [si + 0x16]
    log "18h", word [si + 0x18]
    lea ax, [si + 0x22]
    logm "22h to 29h", ds, ax, 8
    call walk
    kernel LocalCountFree
    log "LocalCountFree", ax
    kernel LocalHeapSize
    log "LocalHeapSize", ax
    kernel GetHeapSpaces, ds
    log "GetHeapSpaces free", ax
    log "of", dx

    ; Blocks
    ALLOCATE one, FIXED_BLOCK, 10
    ALLOCATE two, FIXED_BLOCK, 1
    ALLOCATE three, MOVEABLE_BLOCK, 10
    log "description's free handle", word [si + 0x16]
    mov bx, [si + 0x14]
    log "handles in a table", word [bx]
    mov bx, [three]
    mov ax, [bx]
    log_near "three is at", ax
    log "flags and locks", word [bx + 2]
    ALLOCATE four, MOVEABLE_BLOCK | ZEROED, 20
    kernel LocalAlloc, FIXED_BLOCK, 0
    log "a fixed block of 0 bytes", ax
    ALLOCATE empty, MOVEABLE_BLOCK, 0
    kernel LocalFlags, [empty]
    log "empty flags", ax
    kernel LocalSize, [empty]
    log "empty size", ax
    kernel LocalLock, [empty]
    log "empty LocalLock", ax
    call walk
    kernel LocalSize, [one]
    log "size of one", ax
    sub cx, ax
    log "CX less it", cx
    kernel LocalSize, [two]
    log "size of two", ax
    kernel LocalSize, [three]
    log "size of three", ax
    kernel LocalSize, 0x1235
    log "size of no block", ax

    ; Locks
    kernel LocalLock, [one]
    sub ax, [one]
    log "LocalLock of a fixed block", ax
    kernel LocalFlags, [one]
    log "its flags", ax
    kernel LocalUnlock, [one]
    log "LocalUnlock", ax
    kernel LocalLock, [three]
    mov bx, [three]
    sub ax, [bx]
    log "LocalLock of a moveable block", ax
    kernel LocalLock, [three]
    kernel LocalFlags, [three]
    log "its flags", ax
    kernel LocalUnlock, [three]
    log "LocalUnlock", ax
    kernel LocalUnlock, [three]
    log "LocalUnlock", ax
    kernel LocalUnlock, [three]
    log "LocalUnlock", ax
    mov bx, [three]
    kernel LocalHandle, [bx]
    sub ax, [three]
    log "LocalHandle", ax
    kernel LocalHandle, [one]
    sub ax, [one]
    log "LocalHandle of a fixed block", ax
    kernel LocalHandle, 0x1236
    log "LocalHandle of no block", ax

    ; LocalReAlloc
    mov bx, [three]
    mov bx, [bx]
    mov dword [bx], 'here'
    kernel LocalReAlloc, [three], 100, MOVEABLE_BLOCK
    sub ax, [three]
    log "LocalReAlloc", ax
    mov bx, [three]
    logm "it keeps", ds, [bx], 4
    kernel LocalReAlloc, [one], 200, FIXED_BLOCK
    log "a fixed block that has to move", ax
    kernel LocalReAlloc, [one], 200, MOVEABLE_BLOCK
    mov [one], ax
    log_near "with LMEM_MOVEABLE", ax
    kernel LocalReAlloc, [one], 40, FIXED_BLOCK
    sub ax, [one]
    log "shrunk", ax
    call walk
    kernel LocalReAlloc, [four], 0, MODIFY | MOVEABLE_BLOCK | CAN_DISCARD
    kernel LocalFlags, [four]
    log "modified", ax
    kernel LocalLock, [four]
    kernel LocalReAlloc, [four], 0, MOVEABLE_BLOCK
    log "discarding it locked", ax
    kernel LocalUnlock, [four]
    kernel LocalReAlloc, [four], 0, MOVEABLE_BLOCK
    sub ax, [four]
    log "discarding it", ax
    kernel LocalFlags, [four]
    log "its flags", ax
    mov bx, [four]
    log "its entry", word [bx]
    log "flags and locks", word [bx + 2]
    kernel LocalReAlloc, [four], 30, MOVEABLE_BLOCK | ZEROED
    sub ax, [four]
    log "and back", ax
    kernel LocalFlags, [four]
    log "its flags", ax
    kernel LocalReAlloc, [three], 0, MOVEABLE_BLOCK
    sub ax, [three]
    log "discarding one that is not discardable", ax
    kernel LocalFlags, [three]
    log "its flags", ax
    kernel LocalReAlloc, [two], 0, MOVEABLE_BLOCK
    log "a fixed block to 0", ax
    call walk

    ; Freeing and compacting
    kernel LocalFree, [three]
    log "LocalFree", ax
    mov bx, [three]
    log_near "the free entry's next", [bx]
    log "the free entry", word [bx + 2]
    log_near "free handle", [si + 0x16]
    kernel LocalFree, 0x1234
    log "LocalFree of no block", ax
    ALLOCATE a, MOVEABLE_BLOCK, 100
    ALLOCATE b, MOVEABLE_BLOCK, 60
    ALLOCATE c, MOVEABLE_BLOCK | CAN_DISCARD, 80
    kernel LocalFree, [a]
    kernel LocalCompact, 0
    log "LocalCompact(0)", ax
    call walk
    log "0Eh after it", word [si + 0x0e]
    kernel LocalCompact, 0x3000
    log "LocalCompact(3000h)", ax
    log "0Eh after it", word [si + 0x0e]
    kernel LocalFlags, [c]
    log "the discardable block", ax
    kernel GlobalSize, ds
    mov di, ax
    call walk

    ; Growing
    kernel LocalAlloc, FIXED_BLOCK, 0x1000
    test ax, ax
    setnz al
    mov ah, 0
    log "a block larger than the heap", ax
    kernel GlobalSize, ds
    sub ax, di
    log "the segment grew by", ax
    log "count", word [si + 4]
    kernel LocalHeapSize
    log "LocalHeapSize", ax
    kernel LocalAlloc, FIXED_BLOCK, 0xfff0
    log "FFF0h bytes", ax
    call walk
    kernel LocalShrink, 0, 0x400
    log "LocalShrink", ax

    ; LocalNotify: a full heap that may not grow
    MOV_SEGMENT ax, 1
    kernel LocalNotify, ax, word notified
    mov [old_notify], ax
    mov [old_notify + 2], dx
    ALLOCATE d, MOVEABLE_BLOCK | CAN_DISCARD, 40
    kernel LocalAlloc, FIXED_BLOCK, 0xe000
    log "a block too large", ax
    kernel LocalReAlloc, [d], 0, MOVEABLE_BLOCK
    kernel LocalNotify, dword [old_notify]
    MOV_SEGMENT bx, 1
    cmp dx, bx
    sete bl
    mov bh, 0
    log "LocalNotify gives the function before", bx
    sub ax, notified
    log "its offset", ax

    ; A heap in a global block
    kernel GlobalAlloc, MOVEABLE_BLOCK | ZEROED, dword 0x1000
    mov es, ax
    kernel GlobalLock, ax
    mov [heap], dx
    kernel LocalInit, [heap], 0, 0x800
    log "LocalInit", ax
    push ds
    mov ds, [heap]
    log "its description", word [6]
    mov si, [6]
    log "its first block", word [si + 6]
    log "its last block", word [si + 10]
    call walk
    kernel LocalAlloc, FIXED_BLOCK, 100
    log "LocalAlloc", ax
    kernel LocalAlloc, MOVEABLE_BLOCK, 100
    log "LocalAlloc", ax
    kernel LocalInit, ds, 0x100, 0x5ff
    log "LocalInit(100h, 5FFh)", ax
    log "its description", word [6]
    pop ds

    ; One that begins at 0 or just after it, as MMSYSTEM makes them for Media
    ; Player: KERNEL's own words are there.
    WHOLE_BLOCK 0x80, 0x7f
    WHOLE_BLOCK 0x80, 0x78
    WHOLE_BLOCK 0x80, 0x70
    WHOLE_BLOCK 0x1000, 0xfff
    WHOLE_BLOCK 0x1000, 0xff4
    WHOLE_BLOCK 0x1000, 0xffb
    WHOLE_BLOCK 0x1000, 0xfef
    WHOLE_BLOCK 0x1000, 0xfe0
    WHOLE_BLOCK 0x60, 0x5f
    WHOLE_BLOCK 0x1000, 0xfff, 2
    WHOLE_BLOCK 0x1000, 0xfff, 8

    note "end"
    mov ax, 0x4c00
    int 0x21

notified:                       ; int pascal Notify(message, handle, argument)
    push bp
    mov bp, sp
    log "notify", word [bp + 10]
    cmp word [bp + 10], 0
    jne .handle
    log " largest free block", word [bp + 8]
    log " needed", word [bp + 6]
    jmp .done
.handle:
    log_near " handle", [bp + 8]
.done:
    xor ax, ax
    pop bp
    retf 6

SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
one: dw 0
two: dw 0
three: dw 0
four: dw 0
heap: dw 0
empty: dw 0
a: dw 0
b: dw 0
c: dw 0
d: dw 0
old_notify: dw 0, 0
MODULE_END
