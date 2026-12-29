; SPDX-License-Identifier: GPL-2.0-or-later
; Resources that are loaded with the module (PRELOAD), and when the function
; from SetResourceHandler gets them. USER has one for pointers (type 1) and
; icons (type 3), which makes them fit the screen.
%define MODULE 'HANDLER'
%define RESOURCES
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro RESOURCE 3               ; flags, id, letter
    dw (PLACE(3) >> SHIFT) + (%3 - 'a') * 2, 2, %1, 0x8000 | %2, 0, 0
%endmacro
%macro TYPE 3                   ; type, first id, first letter
    dw 0x8000 | %1, 4
    dd 0
    RESOURCE MOVEABLE | 0x20 | PRELOAD | DISCARDABLE, %2, %3
    RESOURCE MOVEABLE | PRELOAD, %2 + 1, %3 + 1
    RESOURCE MOVEABLE | 0x20 | PRELOAD | DISCARDABLE, %2 + 2, %3 + 2
    RESOURCE MOVEABLE | PRELOAD, %2 + 3, %3 + 3
%endmacro
section resources
    dw SHIFT
    TYPE 10, 1, 'a'
    TYPE 1, 1, 'e'
    TYPE 3, 1, 'i'
    dw 0
    db 0
section resource_data start=PLACE(3) vstart=0
%assign letter 'a'
%rep 12
    times 32 db letter
    %assign letter letter + 1
%endrep
SEGMENT_AGAIN 1

%macro SHOW 2                   ; type, id
    note %strcat('type ', %str(%1), ', ', %str(%2))
    kernel FindResource, [instance], dword %2, dword %1
    mov [resource], ax
    call show_entry
%endmacro
%macro LOAD 2
    SHOW %1, %2
    kernel LoadResource, [instance], [resource]
    mov [memory], ax
    note " after LoadResource"
    call show_entry
    kernel LockResource, [memory]
    mov es, dx
    logm " its data", es, 0, 4
    note " after LockResource"
    call show_entry
%endmacro

show_entry:
    mov es, [module]
    mov bx, [resource]
    mov ax, [es:bx + 4]
    and ax, 0x1077
    log "  flags", ax
    log "  used", word [es:bx + 10]
    mov si, [es:bx + 8]
    test si, si
    jnz .memory
    note "  no memory"
    ret
.memory:
    kernel GlobalFlags, si
    log "  memory's flags", ax
    kernel GlobalSize, si
    logd "  size", dx, ax
    ret

start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
    kernel GetModuleHandle, 0, [instance]
    mov [module], ax

    note "KERNEL's own handler"
    LOAD 10, 1
    LOAD 10, 2
    LOAD 1, 1
    LOAD 1, 2
    LOAD 3, 1
    LOAD 3, 2

    note "a handler of our own"
%macro OURS 1
    MOV_SEGMENT ax, 1
    kernel SetResourceHandler, [instance], dword %1, ax, word handler
    mov [old_handler], ax
    mov [old_handler + 2], dx
%endmacro
    OURS 10
    OURS 1
    OURS 3
    LOAD 10, 3
    LOAD 10, 4
    LOAD 1, 3
    LOAD 1, 4
    LOAD 1, 4
    LOAD 3, 3
    LOAD 3, 4
    LOAD 3, 2

    note "end"
    mov ax, 0x4c00
    int 0x21

handler:                        ; HGLOBAL pascal (memory, module, resource)
    push bp
    mov bp, sp
    push ds
    MOV_SEGMENT ax, 2
    mov ds, ax
    note " our handler"
    mov ax, [bp + 10]
    test ax, ax
    jz .none
    mov es, [module]
    mov bx, [bp + 6]
    sub ax, [es:bx + 8]
    log "  memory is the resource's", ax
    kernel GlobalFlags, [bp + 10]
    log "  its flags", ax
    kernel GlobalSize, [bp + 10]
    logd "  its size", dx, ax
    jmp .call
.none:
    note "  no memory yet"
.call:
    push word [bp + 10]
    push word [bp + 8]
    push word [bp + 6]
    call far [old_handler]
    pop ds
    pop bp
    retf 6

SEGMENT_AGAIN 2
instance: dw 0
module: dw 0
resource: dw 0
memory: dw 0
old_handler: dw 0, 0
MODULE_END
