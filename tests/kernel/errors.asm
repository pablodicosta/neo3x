; SPDX-License-Identifier: GPL-2.0-or-later
; What goes wrong: bad pointers and handles given to KERNEL, the parameter
; error handler K327, a division by zero; and the coprocessor.
%define MODULE 'ERRORS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

BAD_SELECTOR equ 0xfff7         ; nobody has it
; Logs DX:AX of a call.
%macro TRY 2+
    kernel %2
    logd %1, dx, ax
%endmacro
%macro TRY_WORD 2+
    kernel %2
    log %1, ax
%endmacro
; A floating-point instruction with the linker's mark at its FWAIT.
%macro FLOAT 1
    %%at:                       ; ($ would be a place in the relocations)
    RELOCATION 5, 3 | 4, %%at, %1, 0
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0

    ; Bad arguments to KERNEL
    TEXT 'text'
    mov si, last_text
    TRY_WORD "lstrcpy to a bad selector", lstrcpy, word BAD_SELECTOR, word 0, ds, si
    TRY_WORD "lstrcpy from a bad selector", lstrcpy, ds, word buffer, word BAD_SELECTOR, word 0
    TRY_WORD "lstrcat to a bad selector", lstrcat, word BAD_SELECTOR, word 0, ds, si
    TRY_WORD "lstrlen of a bad selector", lstrlen, word BAD_SELECTOR, word 0
    TRY "GlobalLock", GlobalLock, word 0x1234
    TRY "GlobalLock of 0", GlobalLock, word 0
    TRY "GlobalSize of 0", GlobalSize, word 0
    TRY_WORD "GlobalFlags of 0", GlobalFlags, word 0
    TRY_WORD "GlobalUnlock of 0", GlobalUnlock, word 0
    TRY_WORD "GlobalFree of 0", GlobalFree, word 0
    TRY_WORD "GlobalReAlloc of 0", GlobalReAlloc, word 0, dword 100, word 2
    TRY "GlobalHandle of 0", GlobalHandle, word 0
    TRY_WORD "LocalLock of 0", LocalLock, word 0
    TRY_WORD "GetModuleUsage of 0", GetModuleUsage, word 0
    TRY_WORD "GetModuleFileName of 0", GetModuleFileName, word 0x1234, ds, word buffer, word 50
    TRY "GetProcAddress of no module", GetProcAddress, word 0x1234, ds, si
    TRY_WORD "FindResource of no module", FindResource, word 0x1234, ds, si, ds, si
    TRY_WORD "GetExePtr of 0", GetExePtr, word 0
    TRY_WORD "LoadLibrary of no name", LoadLibrary, dword 0
    TRY "GetSelectorBase of 0", GetSelectorBase, word 0
    TRY "GetSelectorLimit of 0", GetSelectorLimit, word 0
    TRY_WORD "GetProfileInt with a bad name", GetProfileInt, word BAD_SELECTOR, word 0, ds, si, word 5
    TRY_WORD "AddAtom of a bad selector", AddAtom, word BAD_SELECTOR, word 0
    TRY "HasGPHandler", HasGPHandler, cs, word start

    ; K327: BX the error, CX:AX the value; the function ends at once
    mov [saved_sp], sp
    mov bp, 0x6666
    mov ax, 0x1111
    mov cx, 0x2222
    mov dx, 0x3333
    mov si, 0x4444
    mov di, 0x5555
    push word 0x9999            ; an argument
    push cs
    call far_function_of_ours
    log "K327 leaves AX", ax
    log " CX", cx
    log " DX", dx
    log " SI", si
    log " DI", di
    log " BP", bp
    log " ES", es
    mov ax, sp
    sub ax, [saved_sp]
    log " SP", ax

    ; A function that marks its frame as that of a far call, with BP + 1; and a caller with an odd BP
    mov bp, 0x6666
    push word 0x9999
    push cs
    call marked_function_of_ours
    log "K327 with a marked frame leaves BP", bp
    mov ax, sp
    sub ax, [saved_sp]
    log " SP", ax
    mov bp, 0x6667
    push word 0x9999
    push cs
    call far_function_of_ours
    log " an odd BP without a mark", bp
    xor bp, bp

    ; A warning only
    push bp
    mov bp, sp
    push word .wrong
    note "a warning"
    mov ax, 0x1111
    mov bx, 0xe001              ; bit 15: only a warning
    mov cx, 0x2222
    mov dx, 0x3333
    CALL_IMPORT KERNEL, KERNEL_HandleParamError
    log "a warning keeps AX", ax
    log " BX", bx
    log " CX", cx
    log " DX", dx
    mov ax, sp
    sub ax, bp
    log " SP less BP", ax
    jmp .fine
.wrong:
    note "it should have come back"
.fine:
    mov sp, bp
    pop bp
    TRY_WORD "LogError", LogError, word 0x0401, dword 0
    TRY_WORD "LogParamError", LogParamError, word 0x7020, cs, word start, dword 0

    ; A division by zero with a handler of our own
    mov ax, 0x3500
    int 0x21
    mov ax, es
    test ax, ax
    setnz al
    mov ah, 0
    log "there is a handler for it", ax
    push ds
    MOV_SEGMENT ax, 1
    mov ds, ax
    mov dx, divided
    mov ax, 0x2500
    int 0x21
    pop ds
    mov ax, 0x3500
    int 0x21
    mov ax, es
    mov dx, cs
    sub ax, dx
    sub bx, divided
    logd "now ours", ax, bx
    mov ax, 100
    xor dx, dx
    xor cx, cx
    mov si, 0x4321
.division:
    div cx
.after:
    log "after the division, AX", ax
    log " SI", si
    mov bx, [fault_ip]
    sub bx, .division
    log " the handler saw IP at", bx
    mov ax, [fault_cs]
    mov dx, cs
    sub ax, dx
    log " CS", ax

    ; INT 3Dh and the instructions of the coprocessor
    fninit
    fnstcw [control]
    log "control word after FNINIT", word [control]
    FLOAT 5                     ; FIDRQQ: FWAIT and an instruction
.fild:
    db 0x9b, 0xdf, 0x06
    dw seven                    ; fild word [seven]
    FLOAT 5
    db 0x9b, 0xde, 0x0e
    dw six                      ; fimul word [six]
    FLOAT 5
    db 0x9b, 0xdf, 0x1e
    dw result                   ; fistp word [result]
    FLOAT 6                     ; FIWRQQ: NOP and FWAIT
.wait:
    db 0x90, 0x9b
    log "7 * 6", word [result]
    logm "the FWAIT became", cs, word .wait, 2
    logm "FWAIT and an instruction", cs, word .fild, 4
    note "end"
    mov ax, 0x4c00
    int 0x21

divided:                        ; an interrupt frame: IP, CS, flags
    push bp
    mov bp, sp
    push ds
    push ax
    MOV_SEGMENT ax, 2
    mov ds, ax
    mov ax, [bp + 2]
    mov [fault_ip], ax
    mov ax, [bp + 4]
    mov [fault_cs], ax
    mov word [bp + 2], start.after
    pop ax
    pop ds
    pop bp
    iret

marked_function_of_ours:
    inc bp
    push bp
    mov bp, sp
    push word far_function_of_ours.end
    mov bx, 0x6041
    CALL_IMPORT KERNEL, KERNEL_HandleParamError
    note "K327 came back"
    mov sp, bp
    pop bp
    dec bp
    retf 2

    EXPORT 1, 'REFUSES', far_function_of_ours
far_function_of_ours:           ; as USER's functions begin: the address where the
    push bp                     ; function ends lies below BP
    mov bp, sp
    push word .end
    mov bx, 0x6041
    CALL_IMPORT KERNEL, KERNEL_HandleParamError
    note "K327 came back"
    mov sp, bp
    pop bp
.end:
    retf 2

SEGMENT_AGAIN 2
saved_sp: dw 0
fault_ip: dw 0
fault_cs: dw 0
control: dw 0
seven: dw 7
six: dw 6
result: dw 0
buffer: times 100 db 0
MODULE_END
