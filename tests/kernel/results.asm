; SPDX-License-Identifier: GPL-2.0-or-later
; What KERNEL's functions leave in other registers than those of their result.
; GDI and USER look at CX with JCXZ after many of them, and at DX or ES after some.
%define MODULE 'RESULTS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

MARK equ 0x1234                 ; none of the functions returns this
%macro CHECK 2+                 ; name, function and arguments (none in CX)
    mov cx, MARK
    kernel %2
    call log_cx
    db %1, 0
%endmacro

log_cx:
    LOG_ENTER
    mov al, ':'
    stosb
    mov bx, [bp + 12]           ; the caller's CX, AX and DX
    mov cx, [bp + 14]
    mov dx, [bp + 10]
    mov si, texts.kept
    cmp bx, MARK
    je .found
    mov si, texts.zero
    test bx, bx
    jz .found
    mov si, texts.ax
    cmp bx, cx
    je .found
    mov si, texts.dx
    cmp bx, dx
    je .found
    mov si, texts.other
.found:
    cs lodsb
    test al, al
    jz .done
    stosb
    jmp .found
.done:
    LOG_LEAVE 0

texts:
.kept: db ' CX stays', 0
.zero: db ' CX is 0', 0
.ax: db ' CX is AX', 0
.dx: db ' CX is DX', 0
.other: db ' CX is something else', 0
.same: db ': the same', 0
.another: db ': another', 0

%macro COMPARE 3                ; name, two values
    mov ax, %2
    mov dx, %3
    call log_comparison
    db %1, 0
%endmacro

log_comparison:
    LOG_ENTER
    mov si, texts.same
    mov ax, [bp + 14]
    cmp ax, [bp + 10]
    je .copy
    mov si, texts.another
.copy:
    cs lodsb
    test al, al
    jz .done
    stosb
    jmp .copy
.done:
    LOG_LEAVE 0

start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0

    note "the local heap"
    CHECK "LocalAlloc", LocalAlloc, 2, 20
    mov [block], ax
    CHECK "LocalAlloc, fixed", LocalAlloc, 0, 20
    mov [fixed], ax
    CHECK "LocalAlloc, too much", LocalAlloc, 2, 65000
    CHECK "LocalReAlloc", LocalReAlloc, [block], 40, 2
    CHECK "LocalReAlloc, too much", LocalReAlloc, [block], 65000, 2
    CHECK "LocalLock", LocalLock, [block]
    CHECK "LocalLock again", LocalLock, [block]
    CHECK "LocalLock, fixed", LocalLock, [fixed]
    CHECK "LocalUnlock", LocalUnlock, [block]
    CHECK "LocalUnlock again", LocalUnlock, [block]
    CHECK "LocalSize", LocalSize, [block]
    kernel LocalLock, [block]
    CHECK "LocalFlags", LocalFlags, [block]

    note "the global heap"
    CHECK "GlobalAlloc", GlobalAlloc, 2, dword 100
    mov [block], ax
    CHECK "GlobalAlloc, fixed", GlobalAlloc, 0, dword 100
    mov [fixed], ax
    CHECK "GlobalAlloc, too much", GlobalAlloc, 2, dword 0x7000000
    CHECK "GlobalReAlloc", GlobalReAlloc, [block], dword 200, 2
    CHECK "GlobalReAlloc, too much", GlobalReAlloc, [block], dword 0x7000000, 2
    CHECK "GlobalLock", GlobalLock, [block]
    CHECK "GlobalUnlock", GlobalUnlock, [block]
    CHECK "GlobalFlags", GlobalFlags, [block]
    CHECK "GlobalFree", GlobalFree, [block]
    CHECK "GlobalFree, fixed", GlobalFree, [fixed]
    CHECK "GlobalAlloc, discardable", GlobalAlloc, 0x102, dword 100
    mov [block], ax
    CHECK "GlobalLock", GlobalLock, [block]
    CHECK "GlobalFlags", GlobalFlags, [block]
    CHECK "GlobalUnlock", GlobalUnlock, [block]
    kernel GlobalReAlloc, [block], dword 0, 2
    CHECK "GlobalLock, discarded", GlobalLock, [block]
    CHECK "GlobalFlags, discarded", GlobalFlags, [block]

    note "modules and resources"
    kernel GetExePtr, [instance]
    mov [module], ax
    CHECK "GetExePtr", GetExePtr, [instance]
    CHECK "GetModuleUsage", GetModuleUsage, [module]
    CHECK "GetModuleFileName", GetModuleFileName, [module], ds, word name, 80
    CHECK "LockResource", LockResource, [block]
    kernel MakeProcInstance, cs, word start, [instance]
    CHECK "FreeProcInstance", FreeProcInstance, dx, ax

    note "DX after words"
    kernel GlobalAlloc, 2, dword 100
    mov [block], ax
    kernel GlobalLock, [block]
    mov [selector], dx
    kernel GlobalFix, [block]
    mov [fixed], ax
    COMPARE "GlobalFix, the selector", dx, [selector]
    COMPARE " its AX, the handle", [block], [fixed]
    kernel GlobalUnfix, [block]
    mov [fixed], ax
    COMPARE "GlobalUnfix, the selector", dx, [selector]
    COMPARE " its AX, the handle", [block], [fixed]
    kernel GetTaskDS
    COMPARE "GetTaskDS, the instance", dx, [instance]
    mov dx, MARK
    kernel GetExpWinVer, [instance]
    log "GetExpWinVer DX", dx
    TEXT 'LIBONE.DLL'
    kernel LoadModule, ds, last_text, dword -1
    log "LoadModule, a library DX", dx
    mov word [parameters + 2], tail
    mov [parameters + 4], ds
    mov word [parameters + 6], show
    mov [parameters + 8], ds
    TEXT 'TASKB.EXE'
    kernel LoadModule, ds, last_text, ds, word parameters
    mov [selector], dx
    kernel GetCurrentTask       ; it is still there, and the first of the list
    COMPARE "LoadModule, the task", dx, [selector]
    TEXT 'NONE.DLL'
    mov dx, MARK
    kernel LoadModule, ds, last_text, dword -1
    log "LoadModule, no file DX", dx

    note "ES after GetCodeInfo"
    kernel GetCodeInfo, cs, word start, ds, word information
    mov [selector], es
    COMPARE "GetCodeInfo, the module", [module], [selector]
    push ds
    pop es
    kernel GetCodeInfo, dword 0, ds, word information
    mov [selector], es
    log "GetCodeInfo, no code", ax
    COMPARE " its ES, the module", [module], [selector]

    note "expanded memory, for SHELL"
    mov bx, MARK
    mov cx, MARK
    mov dx, MARK
    CALL_WITH KERNEL, 157, 5, 0
    log " AX", ax
    log " BX", bx
    log " CX", cx
    log " DX", dx

    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
instance: dw 0
module: dw 0
block: dw 0
fixed: dw 0
selector: dw 0
parameters: times 7 dw 0
show: dw 2, 1
tail: db 1, 'y', 13
information: times 16 db 0
name: times 80 db 0
MODULE_END
