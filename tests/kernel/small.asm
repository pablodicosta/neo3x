; SPDX-License-Identifier: GPL-2.0-or-later
; Small and private functions: what each returns, which registers it keeps and
; how many bytes of arguments it removes.
%define MODULE 'SMALL'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

; Calls it with zeros and one last argument on the stack.
%macro ASK 1-2 0                ; function, last argument
    note %str(%1)
    mov [before], sp
    times 5 push word 0
    push word %2
    mov [pushed], sp
    mov ax, 0x1111
    mov bx, 0x2222
    mov cx, 0x3333
    mov dx, 0x4444
    kernel %1
%%back:
    %define ASK_RETURN %%back
    mov [result], ax
    mov ax, sp
    mov sp, [before]
    sub ax, [pushed]
    log " removes", ax
    log " AX", word [result]
%endmacro
%macro ASK_LONG 1-2 0
    ASK %1, %2
    log " DX", dx
%endmacro
; For one that keeps BX and CX, and DX or returns something in it.
%macro ASK_KEEPS 1-2 0
    ASK_LONG %1, %2
    log " BX", bx
    log " CX", cx
%endmacro
%macro SIGNAL_HANDLER 1         ; what the task database says of it
    mov es, [task]
    log %strcat(%1, ' type'), word [es:0x24]
    mov ax, [es:0x26]
    sub ax, handler
    log " offset less ours", ax
%endmacro

%macro BREAK_HANDLER 2         ; segment and offset of the function for INT 3
    mov dx, %2
    push ds
    push %1
    pop ds
    mov ax, 0x2503
    int 0x21
    pop ds
%endmacro
%macro SHOW_BREAK 0
    log " our function was called", word [breaks]
    log " it returns to our code", word [ours]
    log " the place less the one after the call", word [difference]
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel GetCurrentTask
    mov [task], ax

    ASK_KEEPS EnableDos
    ASK_KEEPS DisableDos
    ASK_KEEPS EnableKernel
    ASK_KEEPS GetLastDiskChange
    ASK_KEEPS ValidateCodeSegments
    ASK_KEEPS ValidateFreeSpaces
    ASK_KEEPS MemoryFreed
    ASK_KEEPS LimitEmsPages
    ASK_KEEPS A20Proc
    ASK_KEEPS ReplaceInst
    ASK_KEEPS FlushCachedFileHandle
    ASK_KEEPS IsRomModule
    ASK_KEEPS IsRomFile
    ASK_KEEPS DiagQuery
    ASK_KEEPS DiagOutput
    ASK_KEEPS Bunny_351
    ASK_KEEPS GetWinDebugInfo
    ASK_KEEPS SetWinDebugInfo
    ASK_KEEPS GetFreeMemInfo
    ASK_LONG SetSwapAreaSize, 0x20
    ASK IsSharedSelector
    ASK_LONG GetAppCompatFlags
    ASK IsWinOldApTask
    ASK SwapRecording
    ASK SwapRecording, 1

    ; ES:BX is a block for NetBIOS, which is not there.
    push ds
    pop es
    mov bx, netbios_block
    mov ax, 0x1111
    kernel NetBIOSCall
    log "NetBIOSCall: AX", ax
    logm " the block", ds, netbios_block, 4

    ; A breakpoint: nobody has a function for it, then we do.
    ASK_KEEPS DebugBreak
    BREAK_HANDLER cs, break_handler
    mov word [place], after_break
    mov word [frame], 6             ; behind IP, CS and flags
    ASK_KEEPS DebugBreak
    after_break equ ASK_RETURN
    SHOW_BREAK

    note "INT 3"
    mov word [place], after_int
    mov word [frame], 0
    int3
after_int:
    SHOW_BREAK

    ; A byte that is 1 while a disk error is shown
    kernel GetLPErrMode
    mov es, dx
    mov bx, ax
    logm "GetLPErrMode points to", es, bx, 1

    ; The function for Ctrl-Break
    MOV_SEGMENT ax, 1
    mov [code], ax
    mov es, [task]
    log "type at the start", word [es:0x24]
    kernel SetSigHandler, word [code], word handler, ds, word old_handler, ds, word old_type, word 1, word 1
    log "SetSigHandler", ax
    log " the old type", word [old_type]
    mov ax, [old_handler + 2]
    test ax, ax
    setnz al
    mov ah, 0
    log " there was a handler", ax
    SIGNAL_HANDLER "ours:"
    kernel SetSigHandler, dword 0, ds, word old_handler, ds, word old_type, word 0, word 1
    log "SetSigHandler", ax
    log " the old type", word [old_type]
    mov ax, [old_handler]
    sub ax, handler
    log " the old offset less ours", ax
    mov es, [task]
    log " type now", word [es:0x24]

    ; Whose segment a selector is, by the private 404, and 403 to change it
    kernel GlobalAlloc, 2, dword 100
    mov [memory], ax
    kernel FarGetOwner, [memory]
    mov [owner], ax
    kernel GetCurrentPDB
    sub ax, [owner]
    log "owner less PSP", ax
    kernel FarSetOwner, [memory], word 0x0777
    kernel FarGetOwner, [memory]
    log "owner after FarSetOwner", ax
    kernel FarSetOwner, [memory], [owner]
    note "end"
    mov ax, 0x4c00
    int 0x21

handler:
    retf

break_handler:                  ; IP, CS, flags; behind them where KERNEL returns to
    push bp
    mov bp, sp
    pusha
    push ds
    MOV_SEGMENT ax, 2
    mov ds, ax
    inc word [breaks]
    mov ax, cs
    cmp ax, [bp + 4]
    sete byte [ours]
    mov si, [frame]
    mov ax, [bp + si + 2]
    sub ax, [place]
    mov [difference], ax
    pop ds
    popa
    pop bp
    iret

SEGMENT_AGAIN 2
task: dw 0
code: dw 0
before: dw 0
pushed: dw 0
result: dw 0
memory: dw 0
owner: dw 0
old_type: dw 0
old_handler: dw 0, 0
breaks: dw 0
ours: dw 0
place: dw 0
frame: dw 0
difference: dw 0
netbios_block:
    db 0x7f                     ; a command that does not exist
    times 63 db 0
MODULE_END
