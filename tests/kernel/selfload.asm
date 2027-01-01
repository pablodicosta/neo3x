; SPDX-License-Identifier: GPL-2.0-or-later
; A program that loads itself (SDK, Programmer's Reference, volume 1, chapter
; 24): KERNEL only loads the first segment. A table there says where the
; program's functions are, for the start (BootApp), for a segment (LoadAppSeg)
; and for the end (ExitProc), and gets the addresses of three of KERNEL's.
; They log how they are called, and what KERNEL's answer. `selves` starts it.
%define MODULE 'SELFLOAD'
%define SELF_LOADING
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
    db 'A0'
    dw 0
    dw boot_app, SELF           ; the selector is filled in by a relocation
    dw load_segment, SELF
    dd 0
my_alloc: dd 0
entry_address: dd 0
    dw exit_program, SELF
    times 4 dw 0
set_owner: dd 0
SELF equ 0xffff
    RELOCATION 2, 0, 6, 1, 0
    RELOCATION 2, 0, 10, 1, 0
    RELOCATION 2, 0, 26, 1, 0
%include "log.inc"

%define MODULE_TABLE_SEGMENTS 0x22
; ES:BX the entry of the segment table for the number in AX, of the module in ES
segment_entry:
    push ax
    push dx
    dec ax
    mov dx, 10
    mul dx
    mov bx, ax
    add bx, [es:MODULE_TABLE_SEGMENTS]
    pop dx
    pop ax
    ret

%macro SHOW_ENTRY 0             ; ES:BX
    log "  length", word [es:bx + 2]
    log "  flags", word [es:bx + 4]
    log "  room", word [es:bx + 6]
    push ax
    mov ax, [es:bx + 8]
    test ax, ax
    setnz al
    mov ah, 0
    log "  has a handle", ax
    pop ax
%endmacro
%macro SHOW_SELECTOR 2          ; title, selector: its rights and its size
    push eax
    push si
    mov si, %2
    xor eax, eax
    lar ax, si
    and ah, 0xfe
    log %1, ax
    pop si
    pop eax
%endmacro
%macro IS_ZERO 2                ; title, word
    push ax
    mov ax, %2
    test ax, ax
    setz al
    mov ah, 0
    log %1, ax
    pop ax
%endmacro

; BootApp(module, file)
boot_app:
    push bp
    mov bp, sp
    sub sp, 4
    push ds
    push si
    push di
    note "BootApp"
    mov es, [bp + 8]
    log " the module begins with", word [es:0]
    log " SP in its table", word [es:0x18]
    log " SS in its table", word [es:0x1a]
    IS_ZERO " no file", word [bp + 6]
    SHOW_SELECTOR " rights of the module", word [bp + 8]
    mov ax, ss
    mov cx, ds
    sub ax, cx
    IS_ZERO " SS is DS", ax
    mov ax, sp
    and ax, 0xf800
    log " SP, in units of 2 KB", ax
    kernel GetCurrentTask
    IS_ZERO " no task", ax
    IS_ZERO " MyAlloc is not there", word [cs:my_alloc + 2]
    IS_ZERO " EntryAddrProc is not there", word [cs:entry_address + 2]
    IS_ZERO " SetOwner is not there", word [cs:set_owner + 2]

    mov es, [bp + 8]
    mov ax, 1
.each:
    cmp ax, [es:0x1c]
    ja .allocated
    mov [bp - 2], ax
    log " segment", ax
    call segment_entry
    SHOW_ENTRY
    cmp ax, 1
    je .next                    ; KERNEL's work
    mov cx, [es:bx + 6]
    cmp ax, [es:0x0e]
    jne .not_data
    add cx, [es:0x10]           ; with the heap and the stack
    add cx, [es:0x12]
    add cx, 15
    shr cx, 4
    mov dx, 4
    jmp .allocate
.not_data:
    xor dx, dx
    test word [es:bx + 4], PRELOAD
    jnz .allocate
    xor cx, cx                  ; only a handle, until it is needed
.allocate:
    push word [es:bx + 4]       ; flags, size, shift
    push cx
    push dx
    mov cx, 0x1111
    call far [cs:my_alloc]
    mov [bp - 4], dx
    IS_ZERO "  MyAlloc: CX is 0", cx    ; but without memory it means nothing else
    test ax, ax
    jz .only_handle
    sub cx, dx
    log "  CX less DX", cx
.only_handle:
    test ax, ax
    jz .no_memory
    sub ax, dx
.no_memory:
    log "  MyAlloc: selector less handle, or 0", ax
    mov ax, dx
    or ax, 1
    SHOW_SELECTOR "  rights", ax
    kernel GlobalFlags, [bp - 4]
    log "  GlobalFlags", ax
    kernel GlobalSize, [bp - 4]
    log "  GlobalSize", ax
    mov ax, [bp - 4]
    or ax, 1
    push ax
    push word [bp + 8]
    call far [cs:set_owner]
    mov es, [bp + 8]
    mov ax, [bp - 2]
    call segment_entry
    mov cx, [bp - 4]
    mov [es:bx + 8], cx
    or word [es:bx + 4], 2      ; it has memory
    test word [es:bx + 4], PRELOAD
    jz .next
    push word [bp + 8]
    push word [bp + 6]
    push word [bp - 2]
    push cs
    call load_segment
    mov es, [bp + 8]
.next:
    mov ax, [bp - 2]
    inc ax
    jmp .each
.allocated:
    ; A loader may change its own segment, for example unpack itself there.
    kernel AllocCStoDSAlias, cs
    mov ds, ax
    mov word [changed], 0x5678
    push word 0
    pop ds
    kernel FreeSelector, ax
    ; Some write the whole size of the data segment into the table, with heap and stack,
    ; and where the stack begins, which KERNEL would get wrong then.
    mov es, [bp + 8]
    mov ax, [es:0x0e]
    call segment_entry
    mov cx, [es:0x12]
    add cx, [es:bx + 6]
    sub cx, 0x100
    mov [es:0x18], cx
    mov cx, [es:0x10]
    add cx, [es:0x12]
    add [es:bx + 6], cx
    log " room for data", word [es:bx + 6]
    note "BootApp ends"
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    mov ax, [es:0xf4]           ; what `selves` wants
    pop di
    pop si
    pop ds
    mov sp, bp
    pop bp
    retf 4

changed: dw 0

; LoadAppSeg(module, file, number)
load_segment:
    push bp
    mov bp, sp
    sub sp, 6
    push ds
    push si
    push di
    mov ax, [bp + 6]
    log "LoadAppSeg", ax
    log " what BootApp wrote into this segment", word [cs:changed]
    mov ax, [bp + 8]
    inc ax
    IS_ZERO " without a file", ax
    test ax, ax
    jnz .with_file
    ; The first time it refuses, as real loaders do; later it opens the file.
    cmp word [bp + 6], 4
    jne .with_file
    push es
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    xor word [es:0xf6], 1
    test word [es:0xf6], 1
    pop es
    jz .with_file
    note " refused"
    xor ax, ax
    jmp .leave
.with_file:
    mov ax, [bp + 6]
    mov es, [bp + 10]
    call segment_entry
    log " flags", word [es:bx + 4]
    ; The handle of the file, which was closed when it is -1
    mov cx, [bp + 8]
    mov [bp - 2], cx
    cmp cx, -1
    jne .open
    mov si, [es:0x0a]
    lea dx, [si + 8]
    push es
    pop ds
    mov ax, 0x3d00
    int 0x21
    mov [bp - 2], ax
    mov es, [bp + 10]
.open:
    mov ax, [bp + 6]
    call segment_entry
    mov ax, [es:bx + 8]
    mov [bp - 4], ax
    kernel GlobalSize, ax
    IS_ZERO " it was thrown out", ax
    test ax, ax
    jnz .has_memory
    mov es, [bp + 10]
    mov ax, [bp + 6]
    call segment_entry
    kernel GlobalReAlloc, [bp - 4], 0, [es:bx + 6], 2
    IS_ZERO " GlobalReAlloc failed", ax
.has_memory:
    kernel GlobalHandle, [bp - 4]
    mov [bp - 6], dx            ; the selector
    ; Another one to write with: 1, 2 and 4 are data
    kernel AllocCStoDSAlias, dx
    push ax
    mov es, [bp + 10]
    mov ax, [bp + 6]
    call segment_entry
    mov ax, [es:bx]
    mov cx, [es:0x32]
    xor dx, dx
.shift:
    shl ax, 1
    rcl dx, 1
    loop .shift
    mov cx, dx
    mov dx, ax
    mov si, [es:bx + 2]
    mov bx, [bp - 2]
    mov ax, 0x4200
    int 0x21
    pop ds
    push ds
    mov cx, si
    xor dx, dx
    mov ah, 0x3f
    int 0x21
    log " bytes read", ax
    push word 0
    pop ds
    kernel FreeSelector         ; what is still on the stack
    cmp word [bp + 8], -1
    jne .keep
    mov bx, [bp - 2]
    mov ah, 0x3e
    int 0x21
.keep:
    mov es, [bp + 10]
    mov ax, [bp + 6]
    call segment_entry
    or word [es:bx + 4], 4      ; it is loaded
    mov ax, [bp - 6]
.leave:
    pop di
    pop si
    pop ds
    mov sp, bp
    pop bp
    retf 6

; ExitProc(module): the stack may be small, so it only leaves a mark for
; `selves`, in the part of the BIOS' data that is free for programs.
exit_program:
    push bp
    mov bp, sp
    push ds
    push es
    mov es, [bp + 6]
    mov ax, [es:0]
    MOV_IMPORT bx, KERNEL, KERNEL_CONST_0040H
    mov ds, bx
    inc word [0xf0]
    mov [0xf2], ax
    pop es
    pop ds
    pop bp
    retf 2

start:
    mov [previous], si
    mov [first_sp], sp
    kernel InitTask
    kernel WaitEvent, 0
    note "start"
    log " SP", word [first_sp]
    kernel GlobalSize, ds
    log " size of the data", ax
    IS_ZERO " the only instance", word [previous]
    logs " its data", ds, text
    kernel GetModuleHandle, ds, word name
    mov [module], ax
    mov ax, ds
    or ax, 1
    mov es, [module]
    mov cx, ax
    mov ax, [es:0x0e]
    call segment_entry
    mov ax, [es:bx + 8]
    or ax, 1
    sub ax, cx
    log " DS less the handle in the table", ax
    log " SP in the table", word [es:0x18]
    cmp word [previous], 0
    jne .end
%macro CALL_IT 2                ; title, ordinal
    push word [module]
    push word %2
    xor cx, cx
    call far [cs:entry_address]
    mov [pointer], ax
    mov [pointer + 2], dx
    sub cx, dx                  ; some loaders look at CX
    log %strcat(%1, ": CX less DX"), cx
    log %1, ax
    IS_ZERO " no segment", dx
    call far [pointer]
    log " it gives", ax
%endmacro
    CALL_IT "EntryAddrProc of 1", 1
    CALL_IT "EntryAddrProc of 2", 2
    push word [module]
    push word 9
    mov cx, 0x1111
    call far [cs:entry_address]
    logd "EntryAddrProc of 9", dx, ax
    log " CX", cx
    push word [module]          ; a constant of another module
    kernel GetModuleHandle, ds, word kernel_name
    pop cx
    push ax
    push word 178               ; __WINFLAGS
    xor cx, cx
    call far [cs:entry_address]
    logd "EntryAddrProc of a constant", dx, ax
    log " CX", cx
    kernel GetProcAddress, [module], dword 2
    logd "GetProcAddress of 2, in a program", dx, ax
    note "thrown out, and called again"
    kernel GlobalHandle, [pointer + 2]
    kernel GlobalReAlloc, ax, dword 0, 2
    IS_ZERO " GlobalDiscard failed", ax
    call far [pointer]
    log " it gives", ax
    mov byte [text], 'R'        ; the other instance reads its data from the file
    note "a second instance"
    kernel WinExec, ds, word program, word 1
    cmp ax, 32
    setae al
    mov ah, 0
    log " it was started", ax
.wait:
    kernel Yield
    kernel GetNumTasks
    cmp ax, 2
    ja .wait
    logs "its data is still", ds, text
.end:
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
text: db 'read by its own loader', 0
name: db 'SELFLOAD', 0
kernel_name: db 'KERNEL', 0
program: db 'SELFLOAD.EXE', 0
module: dw 0
previous: dw 0
first_sp: dw 0
pointer: dd 0
SEGMENT_BEGIN 3, CODE | MOVEABLE | PRELOAD
    EXPORT 1, 'THREE', three
three:
    mov ax, 0x3333
    retf
SEGMENT_BEGIN 4, CODE | MOVEABLE | DISCARDABLE
    EXPORT 2, 'FOUR', four
four:
    mov ax, 0x4444
    retf
MODULE_END
