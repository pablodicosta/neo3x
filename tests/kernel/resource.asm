; SPDX-License-Identifier: GPL-2.0-or-later
; Resources: finding, loading, locking, throwing out, handlers.
%define MODULE 'RESOURCE'
%define RESOURCES
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

; The table: types, each with its resources; then the names.
%macro RESOURCE 4               ; label of the data, length, flags, id
    dw (PLACE(3) >> SHIFT) + ((%1 - resource_data) >> SHIFT), ((%2) + 15) >> SHIFT, %3, %4, 0, 0
%endmacro
section resources
    dw SHIFT
    dw 0x8000 | 10, 3           ; RCDATA
    dd 0
    RESOURCE data_1, 40, MOVEABLE | 0x20 | DISCARDABLE, 0x8001
    RESOURCE data_2, 100, MOVEABLE | 0x20, name_second
    RESOURCE data_3, 6, MOVEABLE | 0x20 | PRELOAD, 0x8007
    dw name_type, 1
    dd 0
    RESOURCE data_4, 1000, MOVEABLE | 0x20 | DISCARDABLE, 0x8001
    dw 0
name_second: db 6, 'SECOND'
name_type: db 6, 'MYTYPE'
    db 0
section resource_data start=PLACE(3) vstart=0
resource_data:
data_1: db 'data of the first resource'
    align 16, db 0
    times 16 db 0
data_2: db 'data of the second'
    times 100 db 2
    align 16, db 0
data_3: db 'third', 0
    align 16, db 0
data_4: times 250 db 'four'
    align 16, db 0
SEGMENT_AGAIN 1

%macro FIND_NAMES 2             ; name, type
    TEXT %1
    mov si, last_text
    TEXT %2
    kernel FindResource, [instance], ds, si, ds, last_text
    log %strcat('FindResource ', %1, ' ', %2), ax
%endmacro
%macro FLAGS 1
    kernel GlobalFlags, [%1]
    log %str(%1 flags), ax
%endmacro
; The entry of the resource found: flags (whether in memory), whether it has a
; handle, usage.
%macro ENTRY 1
    mov es, [module]
    mov bx, [%1]
    mov ax, [es:bx + 4]
    and ax, 0x1077
    log %str(entry of %1 flags), ax
    mov ax, [es:bx + 8]
    test ax, ax
    setnz al
    mov ah, 0
    log " has memory", ax
    log " used", word [es:bx + 10]
%endmacro
%macro log_same 2               ; name, the handle to compare AX with
    sub ax, [%2]
    log %1, ax
%endmacro

start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    kernel GetModuleHandle, 0, [instance]
    mov [module], ax

    FIND_NAMES '#1', '#10'
    mov [first], ax
    FIND_NAMES 'SECOND', '#10'
    mov [second], ax
    FIND_NAMES 'second', '#10'
    FIND_NAMES '#7', '#10'
    mov [third], ax
    FIND_NAMES '#1', 'MYTYPE'
    mov [fourth], ax
    FIND_NAMES '#1', 'NOTYPE'
    FIND_NAMES '#9', '#10'
    kernel FindResource, [instance], dword 1, dword 10
    log "by numbers", ax
    kernel FindResource, [module], dword 1, dword 10
    log "by the module", ax

    mov es, [module]
    mov bx, [es:0x24]
    log "table", bx
    logm " shift, type, count", es, bx, 6
    mov ax, [es:bx + 6]
    or ax, [es:bx + 8]
    test ax, ax
    setnz al
    mov ah, 0
    log " has a handler", ax

    kernel SizeofResource, [instance], [first]
    logd "SizeofResource", dx, ax
    kernel SizeofResource, [instance], [third]
    logd "SizeofResource", dx, ax

    ; A discardable one
    ENTRY first
    kernel LoadResource, [instance], [first]
    mov [memory], ax
    FLAGS memory
    ENTRY first
    kernel LockResource, [memory]
    mov [pointer], ax
    mov [pointer + 2], dx
    log "LockResource", ax
    mov es, dx
    logm "data", es, 0, 27
    FLAGS memory
    ENTRY first
    kernel LoadResource, [instance], [first]
    log_same "LoadResource gives the same", memory
    ENTRY first
    kernel GlobalUnlock, [memory]
    log "GlobalUnlock", ax
    kernel GlobalReAlloc, [memory], dword 0, 2
    log_same "GlobalDiscard", memory
    FLAGS memory
    ENTRY first
    kernel LockResource, [memory]
    mov es, dx
    logm "loaded again", es, 0, 8
    kernel GlobalUnlock, [memory]
    kernel FreeResource, [memory]
    log_same "FreeResource", memory
    ENTRY first
    kernel FreeResource, [memory]
    log "FreeResource", ax
    ENTRY first
    FLAGS memory
    kernel FreeResource, [memory]
    log "FreeResource", ax
    ENTRY first

    ; One that is not
    kernel LoadResource, [instance], [second]
    mov [memory], ax
    FLAGS memory
    ENTRY second
    kernel GlobalSize, [memory]
    logd "size", dx, ax
    kernel LockResource, [memory]
    mov es, dx
    logm "data", es, 0, 20
    kernel FreeResource, [memory]
    log "FreeResource", ax
    ENTRY second
    ENTRY third
    kernel LoadResource, [instance], [third]
    mov [memory], ax
    kernel LockResource, [memory]
    mov es, dx
    logm "the preloaded one", es, 0, 6
    ENTRY third
    kernel LoadResource, [instance], 0
    log "LoadResource of none", ax
    kernel LockResource, 0
    logd "LockResource of none", dx, ax

    ; Others
    kernel AccessResource, [instance], [second]
    mov bx, ax
    mov dx, buffer
    mov cx, 18
    mov ah, 0x3f
    int 0x21
    log "AccessResource reads", ax
    logs " it", ds, word buffer
    mov ah, 0x3e
    int 0x21
    kernel AllocResource, [instance], [first], dword 200
    mov [memory], ax
    FLAGS memory
    kernel GlobalSize, [memory]
    logd "size", dx, ax
    kernel FreeResource, [memory]
    log "FreeResource", ax

    ; A handler of our own
    TEXT 'MYTYPE'
    mov si, last_text
    MOV_SEGMENT ax, 1
    kernel SetResourceHandler, [instance], ds, si, ax, word handler
    mov [old_handler], ax
    mov [old_handler + 2], dx
    test dx, dx
    setnz al
    mov ah, 0
    log "SetResourceHandler gives KERNEL's", ax
    kernel LoadResource, [instance], [fourth]
    mov [memory], ax
    FLAGS memory
    kernel LockResource, [memory]
    mov es, dx
    logm "data", es, 0, 8
    kernel GlobalUnlock, [memory]
    kernel SetResourceHandler, [instance], ds, si, dword [old_handler]
    mov bx, cs
    sub dx, bx
    log "SetResourceHandler gives ours", dx
    note "end"
    mov ax, 0x4c00
    int 0x21

handler:                        ; HGLOBAL pascal (memory, module, resource)
    push bp
    mov bp, sp
    push ds
    MOV_SEGMENT ax, 2
    mov ds, ax
    mov ax, [bp + 10]
    test ax, ax
    setnz al
    mov ah, 0
    log "our handler: has memory", ax
    mov ax, [bp + 8]
    log_same " module", module
    log " resource", word [bp + 6]
    kernel GlobalFlags, [bp + 10]
    log " flags", ax
    push word [bp + 10]
    push word [bp + 8]
    push word [bp + 6]
    call far [old_handler]
    mov si, ax
    kernel GlobalLock, si
    mov es, dx
    mov dword [es:0], 'ours'
    kernel GlobalUnlock, si
    mov ax, si
    pop ds
    pop bp
    retf 6

SEGMENT_AGAIN 2
instance: dw 0
module: dw 0
first: dw 0
second: dw 0
third: dw 0
fourth: dw 0
memory: dw 0
pointer: dw 0, 0
old_handler: dw 0, 0
buffer: times 40 db 0
MODULE_END
