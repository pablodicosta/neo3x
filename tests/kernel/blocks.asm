; SPDX-License-Identifier: GPL-2.0-or-later
; TOOLHELP: blocks of global memory, one by one and as a list, compared with what
; KERNEL says of them; and the general numbers.
%define MODULE 'BLOCKS'
%include "ne.inc"
%include "kernel.inc"
%include "toolhelp.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro SHOW_BLOCK 1             ; a handle or a selector: what KERNEL says of it
    push word %1
    pop word [asked]
    call show_block
%endmacro
%macro FIND_BLOCK 2             ; title, a handle or a selector
    push word %2
    pop word [asked]
    SIZE block, GLOBALENTRY_SIZE
    toolhelp GlobalEntryHandle, ds, block, [asked]
    log %1, ax
    test ax, ax
    jz %%none
    SHOW_BLOCK word [asked]
%%none:
%endmacro

start:
    kernel InitTask
    mov [own_psp], es
    kernel WaitEvent, 0
    kernel GetModuleHandle, ds, word name
    mov [own_module], ax
    kernel GetCurrentTask
    mov [own_task], ax

    note "blocks"
    FIND_BLOCK "the data segment", ds
    FIND_BLOCK "a code segment", cs
    kernel GlobalAlloc, 2, dword 0x123
    mov [memory], ax
    FIND_BLOCK "movable memory", [memory]
    kernel GlobalLock, [memory]
    kernel GlobalFix, [memory]
    kernel GlobalPageLock, [memory]
    FIND_BLOCK "the same, fixed and page-locked", [memory]
    mov ax, [memory]
    or ax, 1
    mov [selector], ax
    FIND_BLOCK "the same by its selector", [selector]
    kernel GlobalPageUnlock, [memory]
    kernel GlobalUnfix, [memory]
    kernel GlobalFree, [memory]
    FIND_BLOCK "the same, freed", [memory]
    kernel GlobalAlloc, 0x102, dword 0x200
    mov [memory], ax
    FIND_BLOCK "discardable memory", [memory]
    kernel GlobalReAlloc, [memory], dword 0, 2
    FIND_BLOCK "the same, thrown out", [memory]
    kernel GlobalFree, [memory]
    ; Who owns it: USER takes over what is put on the clipboard with 2080h.
    kernel GlobalAlloc, 2, dword 100
    mov [memory], ax
    kernel GlobalReAlloc, [memory], dword 0, 0x2080
    SAME "GlobalReAlloc with 2080h gives the handle", ax, word [memory]
    FIND_BLOCK "memory that is shared from now on", [memory]
    kernel GlobalReAlloc, [memory], dword 0, 0x80
    FIND_BLOCK "with 80h", [memory]
    kernel GlobalReAlloc, [memory], dword 0, 0x180
    kernel GlobalFlags, [memory]
    log "GlobalFlags after 180h", ax
    kernel GlobalReAlloc, [memory], dword 0, 0x2080
    kernel GlobalFlags, [memory]
    log "GlobalFlags after 2080h", ax
    kernel GlobalFree, [memory]
    FIND_BLOCK "the task", [own_task]
    FIND_BLOCK "the module", [own_module]
    FIND_BLOCK "nothing", 0x1234
    SIZE block, GLOBALENTRY_SIZE
    toolhelp GlobalEntryModule, ds, block, [own_module], 1
    log "GlobalEntryModule, segment 1", ax
    SHOW_BLOCK cs
    SIZE block, GLOBALENTRY_SIZE
    toolhelp GlobalEntryModule, ds, block, [own_module], 3
    log "GlobalEntryModule, one that was not needed yet", ax
    log " size", word [block + 8]
    log " flags", word [block + 0x12]
    log " type", word [block + 0x18]
    log " data", word [block + 0x1a]
    SIZE block, GLOBALENTRY_SIZE
    toolhelp GlobalEntryModule, ds, block, [own_module], 4
    log "GlobalEntryModule, segment 4", ax
    SIZE block, GLOBALENTRY_SIZE
    toolhelp GlobalEntryModule, ds, block, [own_module], 0
    log "GlobalEntryModule, segment 0", ax

    note "the list of blocks"
    CALL_SEGMENT 3, on_demand   ; now there is one that can be thrown out
    SIZE info, GLOBALINFO_SIZE
    toolhelp GlobalInfo, ds, info
    log "GlobalInfo", ax
%macro WALK 3                   ; title, which, word of GlobalInfo that has their number
    mov word [count], 0
    mov word [found], 0
    SIZE block, GLOBALENTRY_SIZE
    toolhelp GlobalFirst, ds, block, %2
    log %1, ax
%%each:
    test ax, ax
    jz %%end
    inc word [count]
    mov ax, ds
    xor ax, [block + 0x0c]
    test ax, 0xfffe
    jnz %%other
    inc word [found]
%%other:
    toolhelp GlobalNext, ds, block, %2
    jmp %%each
%%end:
    mov ax, [count]
    sub ax, [info + %3]
    log " more than GlobalInfo says", ax
    log " type of the last", word [block + 0x18]
    log " our data segment", word [found]
%endmacro
    WALK "GlobalFirst, all", 0, 4
    WALK "GlobalFirst, that can be thrown out", 1, 8
    WALK "GlobalFirst, free", 2, 6
    toolhelp GlobalHandleToSel, 0x1236
    log "GlobalHandleToSel", ax

    note "numbers"
    SIZE manager, MEMMANINFO_SIZE
    toolhelp MemManInfo, ds, manager
    log "MemManInfo", ax
    log " size of a page", word [manager + 0x28]
    xor bx, bx                  ; which are FFFFFFFFh
    mov cx, 9
    mov si, manager + 36
.number:
    shl bx, 1
    cmp dword [si], -1
    jne .known
    inc bx
.known:
    sub si, 4
    loop .number
    log " unknown", bx
    SIZE timer, TIMERINFO_SIZE
    toolhelp TimerCount, ds, timer
    log "TimerCount", ax
    mov eax, [timer + 4]
    sub eax, [timer + 8]
    log " less that of this machine", ax
    SIZE timer, TIMERINFO_SIZE + 1
    toolhelp TimerCount, ds, timer
    log "TimerCount with another size", ax
    note "end"
    mov ax, 0x4c00
    int 0x21

show_block:                     ; [asked]: what KERNEL says of it
    kernel GlobalHandle, [asked]
    SAME "  the handle is KERNEL's", word [block + 0x0c], ax
    kernel GlobalSize, [asked]
    mov bx, [block + 8]
    SAME "  and the size", ax, bx
    kernel GetSelectorBase, [asked]
    SAME "  and the address", ax, word [block + 4]
    cmp word [block + 0x18], 6  ; KRNL386's module table is larger than the published part
    je .module
    log "  size", word [block + 8]
.module:
    cmp word [block + 0x18], 4  ; for the task the original gives some number
    je .task
    log "  locks", word [block + 0x0e]
    log "  page locks", word [block + 0x10]
.task:
    log "  flags", word [block + 0x12]
    log "  local heap", word [block + 0x14]
    SAME "  the owner is our module", word [block + 0x16], word [own_module]
    SAME "  or our PSP", word [block + 0x16], word [own_psp]
    SAME "  or our task", word [block + 0x16], word [own_task]
    log "  type", word [block + 0x18]
    log "  data", word [block + 0x1a]
    ret

SEGMENT_BEGIN 3, CODE | MOVEABLE | DISCARDABLE
on_demand:
    retf

SEGMENT_AGAIN 2
own_module: dw 0
own_task: dw 0
own_psp: dw 0
asked: dw 0
memory: dw 0
selector: dw 0
count: dw 0
found: dw 0
name: db 'BLOCKS', 0
block: times GLOBALENTRY_SIZE db 0
info: times GLOBALINFO_SIZE db 0
manager: times MEMMANINFO_SIZE db 0
timer: times TIMERINFO_SIZE + 1 db 0
MODULE_END
