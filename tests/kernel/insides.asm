; SPDX-License-Identifier: GPL-2.0-or-later
; TOOLHELP: what is inside a segment. The blocks of a local heap, and reading
; and writing any segment.
%define MODULE 'INSIDES'
%include "ne.inc"
%include "kernel.inc"
%include "toolhelp.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro HEAP_INFO 2              ; title, a handle or a selector
    mov word [info + 4], 0
    push word %2
    pop word [asked]
    SIZE info, LOCALINFO_SIZE
    toolhelp LocalInfo, ds, info, [asked]
    log %1, ax
    log " blocks", word [info + 4]
%endmacro
%macro READ 4-5 buffer          ; title, selector, offset, bytes, place for them
    mov dword [buffer], 0
    mov dword [buffer + 4], 0
    toolhelp MemoryRead, %2, dword %3, ds, word %5, dword %4
    logd %1, dx, ax
%endmacro
%macro WRITE 4                  ; title, selector, offset, bytes
    toolhelp MemoryWrite, %2, dword %3, ds, word pattern, dword %4
    logd %1, dx, ax
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0

    note "local memory"
    kernel LocalAlloc, 0, 10            ; fixed
    kernel LocalAlloc, 2, 20            ; movable, locked twice
    mov [handle], ax
    kernel LocalLock, [handle]
    kernel LocalLock, [handle]
    kernel LocalAlloc, 0, 40            ; will be free
    mov [handle], ax
    kernel LocalAlloc, 0, 12
    kernel LocalFree, [handle]
    kernel LocalAlloc, 0xf02, 30        ; discardable
    HEAP_INFO "LocalInfo", ds
    SIZE entry, LOCALENTRY_SIZE
    toolhelp LocalFirst, ds, entry, ds
.each:
    log "a block", ax
    test ax, ax
    jz .end
    log " handle", word [entry + 4]
    log " address", word [entry + 6]
    log " size", word [entry + 8]
    log " flags", word [entry + 0x0a]
    log " locks", word [entry + 0x0c]
    log " type", word [entry + 0x0e]
    SAME " the heap is the data segment", word [entry + 0x10], ds
    log " type of the heap", word [entry + 0x12]
    log " next", word [entry + 0x14]
    toolhelp LocalNext, ds, entry
    jmp .each
.end:
    mov ax, ds
    and ax, 0xfffe
    HEAP_INFO "LocalInfo by the handle", ax
    HEAP_INFO "LocalInfo of code", cs
    kernel GlobalAlloc, 0x42, dword 0x40
    mov [memory], ax
    HEAP_INFO "LocalInfo of memory without a heap", [memory]
    HEAP_INFO "LocalInfo of nothing", 0x1234
    SIZE info, LOCALINFO_SIZE + 1
    toolhelp LocalInfo, ds, info, ds
    log "LocalInfo with another size", ax

    note "reading"
    READ "the data segment", ds, pattern, 8
    logm " bytes", ds, buffer, 8
    mov ax, [memory]
    or ax, 1
    mov [selector], ax
    WRITE "memory, up to its end", [selector], 0x38, 8
    READ " and back", [selector], 0x38, 8
    logm " bytes", ds, buffer, 8
    READ "memory, beyond its end", [selector], 0x3c, 8
    logm " bytes", ds, buffer, 8
    READ "memory, behind its end", [selector], 0x40, 8
    READ "memory, by its handle", [memory], 0x38, 8
    READ "nothing of it", [selector], 0, 0
    WRITE "writing beyond its end", [selector], 0x3c, 8
    READ " and back", [selector], 0x3c, 4
    logm " bytes", ds, buffer, 4
    READ "code", cs, code_bytes, 8
    logm " bytes", ds, buffer, 8
    WRITE "writing code", cs, code_bytes, 8
    logm " bytes", cs, code_bytes, 8
    READ "selector 0", 0, 0, 8
    READ "no selector", 0x1234, 0, 8
    kernel AllocCStoDSAlias, cs
    mov [selector], ax
    READ "another selector for the code", [selector], code_bytes, 8
    kernel FreeSelector, [selector]
    kernel GlobalAlloc, 0x42, dword 0x12000
    or ax, 1
    mov [selector], ax
    WRITE "a large block, across 64 KB", [selector], 0xfffc, 8
    READ " and back", [selector], 0xfffc, 8
    logm " bytes", ds, buffer, 8
    mov ax, [selector]
    add ax, 8
    mov [selector], ax
    mov es, ax
    logm " in the second part", es, 0, 4
    READ "by the selector of the second part", [selector], 0, 4
    logm " bytes", ds, buffer, 4
    note "end"
    mov ax, 0x4c00
    int 0x21
code_bytes: db 'the code'

SEGMENT_AGAIN 2
asked: dw 0
handle: dw 0
memory: dw 0
selector: dw 0
pattern: db 'ABCDEFGH'
buffer: times 8 db 0
info: times LOCALINFO_SIZE + 1 db 0
entry: times LOCALENTRY_SIZE db 0
MODULE_END
