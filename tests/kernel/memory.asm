; SPDX-License-Identifier: GPL-2.0-or-later
; The global heap: sizes, handles, flags, locks, moving, discarding, blocks
; over 64 KB, selectors.
%define MODULE 'MEMORY'
%include "ne.inc"
%include "kernel.inc"
FIXED_BLOCK   equ 0
MOVEABLE_BLOCK equ 2
ZEROED        equ 0x40
MODIFY        equ 0x80
CAN_DISCARD   equ 0x100
NOTIFY        equ 0x4000
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"

%macro SIZE 2                   ; name, handle
    kernel GlobalSize, %2
    logd %str(%1 size), dx, ax
%endmacro
%macro FLAGS 2
    kernel GlobalFlags, %2
    log %str(%1 flags), ax
%endmacro
%macro ALLOCATE 3               ; variable, flags, size
    kernel GlobalAlloc, %2, dword %3
    mov [%1], ax
%endmacro
; What a function gave, as a handle: 0, "same" as before, or another one.
%macro HANDLE 2                 ; name, the handle to compare AX with
    push word [%2]
    call log_handle
    db %1, '=', 0
%endmacro
; Fills a block of up to 64 KB with a pattern, and checks it.
%macro FILL 1
    mov ax, [%1]
    call fill
%endmacro
%macro CHECK_FILL 1
    mov ax, [%1]
    call check
    log %str(%1 keeps), ax
%endmacro

log_handle:                     ; AX: the handle; like log's routines
    LOG_ENTER
    mov eax, 'same'
    mov cx, [bp + 14]           ; the caller's AX
    cmp cx, [bp + 24]
    je .word
    mov eax, 'none'
    test cx, cx
    jz .word
    mov eax, 'new '
.word:
    stosd
    LOG_LEAVE 2

fill:                           ; AX: handle; 100 bytes: 0, 1, 2, ...
    push ax
    kernel GlobalLock, ax
    mov es, dx
    xor di, di
    xor ax, ax
.next:
    mov [es:di], al
    inc al
    inc di
    cmp di, 100
    jb .next
    kernel GlobalUnlock             ; the handle is still on the stack
    ret
check:                          ; AX: handle; AX: how many of the 100 are right
    push ax
    kernel GlobalLock, ax
    mov cx, 0
    test dx, dx
    jz .done
    mov es, dx
    xor di, di
    xor ax, ax
.next:
    cmp [es:di], al
    jne .different
    inc cx
.different:
    inc al
    inc di
    cmp di, 100
    jb .next
.done:
    pop ax
    push cx
    kernel GlobalUnlock, ax
    pop ax
    ret

start:
    kernel InitTask
    kernel WaitEvent, 0

    ; Sizes and flags
%assign n 1
%rep 6
    kernel GlobalAlloc, MOVEABLE_BLOCK, dword n
    mov si, ax
    kernel GlobalSize, si
    logd %str(n bytes take), dx, ax
    kernel GlobalFree, si
    log "GlobalFree", ax
    %assign n n * 7 + 3
%endrep
    ALLOCATE one, MOVEABLE_BLOCK, 100
    mov ax, [one]
    and ax, 7
    log "moveable handle & 7", ax
    FLAGS moveable, [one]
    kernel GlobalLock, [one]
    log "GlobalLock offset", ax
    sub cx, dx
    log "CX less selector", cx
    sub dx, [one]
    log "selector less handle", dx
    FLAGS locked, [one]
    kernel GlobalUnlock, [one]
    log "GlobalUnlock", ax
    kernel GlobalHandle, [one]
    sub ax, [one]
    log "GlobalHandle", ax
    sub dx, [one]
    log "its selector", dx
    mov ax, [one]
    or ax, 1
    mov es, ax
    kernel GlobalHandle, es
    sub ax, [one]
    log "GlobalHandle of the selector", ax
    mov ax, [one]
    or ax, 1
    lar ax, ax
    log "rights", ax
    movzx ebx, word [one]
    or bl, 1
    lsl eax, ebx
    push eax
    pop ax
    log "limit", ax
    pop ax
    kernel GlobalFix, [one]
    FLAGS fixed twice, [one]
    kernel GlobalFix, [one]
    FLAGS fixed twice, [one]
    kernel GlobalUnfix, [one]
    kernel GlobalUnfix, [one]
    FLAGS unfixed, [one]
    kernel GlobalWire, [one]
    log "GlobalWire offset", ax
    sub dx, [one]
    log "GlobalWire selector", dx
    FLAGS wired, [one]
    kernel GlobalUnWire, [one]
    log "GlobalUnWire", ax
    kernel LockSegment, [one]
    HANDLE "LockSegment", one
    FLAGS after LockSegment, [one]
    kernel UnlockSegment, [one]
    HANDLE "UnlockSegment", one
    ALLOCATE two, FIXED_BLOCK, 100
    mov ax, [two]
    and ax, 7
    log "fixed handle & 7", ax
    FLAGS fixed, [two]
    SIZE fixed, [two]
    kernel GlobalFree, [two]
    kernel GlobalAlloc, FIXED_BLOCK, dword 0
    test ax, ax
    setnz al
    mov ah, 0
    log "fixed block of 0 bytes", ax
    kernel GlobalAlloc, MOVEABLE_BLOCK | 0x2000, dword 100
    mov [two], ax
    FLAGS shared, [two]
    kernel GlobalFree, [two]
    kernel GlobalAlloc, MOVEABLE_BLOCK, dword 0x7000000
    log "112 MB", ax

    ; Contents
    FILL one
    CHECK_FILL one
    kernel GlobalReAlloc, [one], dword 5000, ZEROED | MOVEABLE_BLOCK
    HANDLE "GlobalReAlloc", one
    SIZE grown, [one]
    CHECK_FILL one
    mov ax, [one]
    or ax, 1
    mov es, ax
    logm "zeroed behind it", es, 128, 8
    ALLOCATE two, MOVEABLE_BLOCK, 60000     ; something behind it
    kernel GlobalReAlloc, [one], dword 40000, MOVEABLE_BLOCK
    HANDLE "GlobalReAlloc", one
    CHECK_FILL one
    kernel GlobalReAlloc, [one], dword 200, MOVEABLE_BLOCK
    HANDLE "GlobalReAlloc", one
    SIZE shrunk, [one]
    CHECK_FILL one
    kernel GlobalFree, [two]

    ; Moving: everything still has its contents after a compaction
    call many_blocks
    kernel GlobalCompact, dword 0
    test dx, dx
    setnz al
    mov ah, 0
    log "GlobalCompact(0) finds 64 KB or more", ax
    CHECK_FILL one
    call check_many

    ; Discarding
    kernel GlobalAlloc, MOVEABLE_BLOCK, dword 0
    mov [two], ax
    FLAGS empty, [two]
    SIZE empty, [two]
    kernel GlobalLock, [two]
    logd "empty GlobalLock", dx, ax
    kernel GlobalReAlloc, [two], dword 100, MOVEABLE_BLOCK
    HANDLE "GlobalReAlloc", two
    FLAGS filled, [two]
    kernel GlobalFree, [two]
    ALLOCATE two, MOVEABLE_BLOCK | CAN_DISCARD, 1000
    FLAGS discardable, [two]
    kernel GlobalLock, [two]
    FLAGS locked discardable, [two]
    kernel GlobalReAlloc, [two], dword 0, MOVEABLE_BLOCK
    HANDLE "discarding it locked", two
    kernel GlobalLock, [two]
    kernel GlobalUnlock, [two]
    log "GlobalUnlock", ax
    kernel GlobalUnlock, [two]
    log "GlobalUnlock", ax
    kernel GlobalUnlock, [two]
    log "GlobalUnlock", ax
    kernel GlobalReAlloc, [two], dword 0, MOVEABLE_BLOCK
    HANDLE "discarding it", two
    FLAGS discarded, [two]
    SIZE discarded, [two]
    kernel GlobalLock, [two]
    logd "discarded GlobalLock", dx, ax
    kernel GlobalHandle, [two]
    test ax, ax
    setnz al
    mov ah, 0
    log "discarded GlobalHandle", ax
    mov bx, [two]
    or bx, 1
    lar ax, bx
    log "discarded rights", ax
    kernel GlobalReAlloc, [two], dword 100, MOVEABLE_BLOCK
    HANDLE "GlobalReAlloc", two
    FLAGS back, [two]
    ALLOCATE three, MOVEABLE_BLOCK | CAN_DISCARD, 1000
    ALLOCATE four, MOVEABLE_BLOCK, 1000
    kernel GlobalLock, [three]
    kernel GlobalCompact, dword -1
    FLAGS after GlobalCompact(-1), [two]
    FLAGS locked one after it, [three]
    FLAGS moveable one after it, [four]
    kernel GlobalReAlloc, [four], dword 0, MODIFY | MOVEABLE_BLOCK | CAN_DISCARD
    FLAGS modified, [four]
    kernel GlobalReAlloc, [four], dword 0, MODIFY | MOVEABLE_BLOCK
    FLAGS modified back, [four]
    kernel GlobalReAlloc, [four], dword 0, MOVEABLE_BLOCK
    HANDLE "GlobalReAlloc to 0 of a moveable block", four
    FLAGS and it is, [four]

    ; GlobalNotify
    kernel GlobalNotify, cs, word notified
    ALLOCATE five, MOVEABLE_BLOCK | CAN_DISCARD | NOTIFY, 1000
    FLAGS with notify, [five]
    mov word [answer], 0
    kernel GlobalReAlloc, [five], dword 0, MOVEABLE_BLOCK
    HANDLE "discarding it, answer 0", two
    FLAGS kept, [five]
    mov word [answer], 1
    kernel GlobalReAlloc, [five], dword 0, MOVEABLE_BLOCK
    HANDLE "discarding it, answer 1", five
    FLAGS gone, [five]
    log "notified", word [notify_count]
    log "handle", word [notify_handle]
    kernel GlobalNotify, dword 0

    ; Over 64 KB
    ALLOCATE huge, MOVEABLE_BLOCK | ZEROED, 200000
    SIZE huge, [huge]
    mov si, [huge]
    or si, 1
    mov cx, 4
.tile:
    movzx ebx, si
    lsl eax, ebx
    push eax
    pop ax
    pop dx
    logd "tile limit", dx, ax
    kernel GetSelectorBase, si
    push dx
    push ax
    mov bx, [huge]
    or bx, 1
    kernel GetSelectorBase, bx
    pop bx
    pop cx
    sub bx, ax
    sbb cx, dx
    logd "tile base", cx, bx
    add si, 8
    mov ax, [huge]
    or ax, 1
    add ax, 32
    cmp si, ax
    jb .tile
    mov ax, [huge]
    add ax, 9
    kernel GlobalSize, ax
    logd "size of the second tile", dx, ax
    kernel GlobalReAlloc, [huge], dword 0x100001, MOVEABLE_BLOCK
    mov [huge], ax
    kernel GlobalSize, [huge]
    logd "larger than 1 MB", dx, ax
    kernel GlobalReAlloc, [huge], dword 100000, MOVEABLE_BLOCK
    HANDLE "shrinking it", huge
    SIZE huge, [huge]
    kernel GlobalFree, [huge]
    log "GlobalFree", ax
    mov bx, [huge]
    or bx, 1
    xor ax, ax
    lar ax, bx
    log "rights when freed", ax
    kernel GlobalFlags, [huge]
    log "flags when freed", ax

    ; Selectors
    kernel AllocDStoCSAlias, ds
    mov si, ax
    mov bx, ax
    lar ax, bx
    log "code alias", ax
    kernel GetSelectorBase, si
    push dx
    push ax
    kernel GetSelectorBase, ds
    pop bx
    pop cx
    sub ax, bx
    sbb dx, cx
    logd "its base", dx, ax
    kernel FreeSelector, si
    log "FreeSelector", ax
    kernel AllocCStoDSAlias, cs
    mov si, ax
    lar ax, si
    log "data alias", ax
    kernel FreeSelector, si
    kernel AllocSelector, ds
    mov si, ax
    kernel SetSelectorBase, si, dword 0x500
    sub ax, si
    log "SetSelectorBase", ax
    kernel GetSelectorBase, si
    logd "GetSelectorBase", dx, ax
    kernel SetSelectorLimit, si, dword 0x1ff
    log "SetSelectorLimit", ax
    kernel GetSelectorLimit, si
    logd "GetSelectorLimit", dx, ax
    kernel PrestoChangoSelector, ds, si
    sub ax, si
    log "PrestoChangoSelector", ax
    lar ax, si
    log "rights", ax
    kernel FreeSelector, si
    kernel GlobalDosAlloc, dword 1000
    mov si, ax
    mov [two], dx
    movzx eax, dx
    shl eax, 4
    push eax
    kernel GetSelectorBase, si
    pop bx
    pop cx
    sub ax, bx
    sbb dx, cx
    logd "GlobalDosAlloc base", dx, ax
    cmp word [two], 0xa000
    setb al
    mov ah, 0
    log "below 640 KB", ax
    SIZE dos, si
    kernel GlobalDosFree, si
    log "GlobalDosFree", ax

    note "end"
    mov ax, 0x4c00
    int 0x21

notified:                       ; BOOL pascal Notify(HGLOBAL)
    push bp
    mov bp, sp
    push ds
    MOV_SEGMENT ax, 2
    mov ds, ax
    inc word [notify_count]
    mov ax, [bp + 6]
    sub ax, [five]
    mov [notify_handle], ax
    mov ax, [answer]
    pop ds
    pop bp
    retf 2

BLOCKS equ 24
many_blocks:                    ; blocks with their number in them, and gaps
    xor si, si
.next:
    kernel GlobalAlloc, MOVEABLE_BLOCK, dword 3000
    mov [blocks + si], ax
    kernel GlobalLock, ax
    mov es, dx
    mov [es:0], si
    mov [es:2990], si
    kernel GlobalUnlock, [blocks + si]
    add si, 2
    cmp si, BLOCKS * 2
    jb .next
    mov si, 2
.gap:
    kernel GlobalFree, [blocks + si]
    add si, 4
    cmp si, BLOCKS * 2
    jb .gap
    ret
check_many:
    xor si, si
    xor di, di
.next:
    kernel GlobalLock, [blocks + si]
    mov es, dx
    cmp [es:0], si
    jne .wrong
    cmp [es:2990], si
    jne .wrong
    inc di
.wrong:
    kernel GlobalUnlock, [blocks + si]
    kernel GlobalFree, [blocks + si]
    add si, 4
    cmp si, BLOCKS * 2
    jb .next
    log "blocks still right", di
    ret

SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
one: dw 0
two: dw 0
three: dw 0
four: dw 0
five: dw 0
huge: dw 0
answer: dw 0
notify_count: dw 0
notify_handle: dw 0
blocks: times BLOCKS dw 0
MODULE_END
