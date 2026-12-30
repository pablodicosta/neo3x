; SPDX-License-Identifier: GPL-2.0-or-later
; Modules: libraries that come with the program or are loaded by it, finding
; functions, segments that are loaded when they are called.
%define MODULE 'MODULES'
%define DATA_SEGMENT 3
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE LIBONE, 'LIBONE'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
%include "log.inc"

SEGMENT_BEGIN 2, CODE | MOVEABLE | DISCARDABLE
in_segment_2:
    mov ax, 0x2222
    retf
text_in_2: db 'a text among code', 0
    EXPORT 1, 'INTWO', exported_in_2
exported_in_2:
    mov ax, ds
    nop
    inc bp
    push bp
    mov bp, sp
    push ds
    mov ds, ax
    mov ax, [value]
    pop ds
    pop bp
    dec bp
    retf

SEGMENT_BEGIN 3, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1

; An error stays a number; a handle shows as "handle".
%macro log_result 1
    cmp ax, 32
    jb %%error
    note %strcat(%1, '=handle')
    jmp %%done
%%error:
    log %1, ax
%%done:
%endmacro
%macro LOAD_LIBRARY 1
    TEXT %1
    kernel LoadLibrary, ds, last_text
    mov [library], ax
    log_result %strcat('LoadLibrary ', %1)
%endmacro
%macro MODULE_HANDLE 1
    TEXT %1
    kernel GetModuleHandle, ds, last_text
    log_result %strcat('GetModuleHandle ', %1)
%endmacro
%macro ADDRESS 2                ; module, name; the address in [procedure]
    TEXT %2
    kernel GetProcAddress, %1, ds, last_text
    mov [procedure], ax
    mov [procedure + 2], dx
    test dx, dx
    setnz al
    mov ah, 0
    log %strcat('GetProcAddress ', %2), ax
%endmacro
%macro FILE_NAME 1
    kernel GetModuleFileName, %1, ds, word buffer, 80
    logs %strcat('file of ', %str(%1)), ds, word buffer
%endmacro

; What a function said of segment 2, or did with it, and whether that loaded it;
; then it is thrown out again.
%macro LOADED_BY 1
    log %1, ax
    lar ax, si
    shr ax, 15
    log " is it loaded", ax
    kernel GlobalReAlloc, si, dword 0, 2
%endmacro

log_code_info:                  ; the segment's entry in the module table, and more
    log "GetCodeInfo", ax
    log " sector", word [buffer]
    log " length", word [buffer + 2]
    mov ax, [buffer + 4]
    and ax, 0x1117              ; the documented flags
    log " flags", ax
    log " room", word [buffer + 6]
    lar ax, word [buffer + 8]
    log " rights of its handle", ax
    log " alignment", word [buffer + 10]
    log " after it", word [buffer + 12]
    ret

start:
    push di
    kernel InitTask
    kernel WaitEvent, 0
    pop word [instance]

    ; The library that came with the program
    CALL_IMPORT LIBONE, 2
    log "COUNT", ax
    CALL_IMPORT_NAME LIBONE, 'COUNT'
    log "COUNT", ax
    CALL_IMPORT LIBONE, 7
    log "it started", ax
    CALL_IMPORT LIBONE, 3
    sub ax, [instance]
    test ax, ax
    setnz al
    mov ah, 0
    log "its own data segment", ax
    MODULE_HANDLE 'LIBONE'
    mov [module], ax
    MODULE_HANDLE 'libone'
    MODULE_HANDLE 'LIBONE.DLL'
    MODULE_HANDLE 'C:\ANYWHERE\LIBONE.DLL'
    MODULE_HANDLE 'LIBON'
    MODULE_HANDLE 'KERNEL'
    MODULE_HANDLE 'KRNL386.EXE'
    kernel GetModuleUsage, [module]
    log "usage of LIBONE", ax
    FILE_NAME [module]
    mov es, [module]
    logm "its table", es, 0, 2
    log " usage", word [es:2]
    log " flags", word [es:0x0c]
    log " heap", word [es:0x10]
    log " segments", word [es:0x1c]
    log " modules", word [es:0x1e]
    logm " version", es, 0x3e, 2
    mov di, [es:0x22]
    log " segment table", di
    log " segment 1 length", word [es:di + 2]
    log " segment 1 room", word [es:di + 6]
    log " segment 3 length", word [es:di + 22]
    mov bx, [es:8]
    sub bx, di
    log " data segment's entry", bx
    mov di, [es:0x26]
    logm " names", es, di, 10
    mov di, [es:0x0a]
    add di, 8
    logs " path", es, di
    mov di, [es:0x28]
    TEXT 'KERNEL'
    kernel GetModuleHandle, ds, last_text
    mov es, [module]
    sub ax, [es:di]
    log " its first module less KERNEL", ax
    cmp dx, [es:di]
    sete al
    mov ah, 0
    log " DX of GetModuleHandle is KERNEL", ax

    ; Finding functions
    ADDRESS [module], 'COUNT'
    call far [procedure]
    log " gives", ax
    ADDRESS [module], 'Count'
    ADDRESS [module], '#2'
    ADDRESS [module], '#02'
    ADDRESS [module], '#4'
    ADDRESS [module], 'NOTHERE'
    ADDRESS [module], 'LIBONE'
    ADDRESS 0, 'INTWO'
    kernel GetProcAddress, [module], dword 2
    mov [procedure], ax
    mov [procedure + 2], dx
    call far [procedure]
    log "by its number", ax
    kernel GetProcAddress, [module], dword 4
    logd "a number without a function", dx, ax
    TEXT 'KERNEL'
    kernel GetModuleHandle, ds, last_text
    mov si, ax
    ADDRESS si, 'GLOBALALLOC'
    ADDRESS si, 'SetErrorMode'
    TEXT '__AHINCR'
    kernel GetProcAddress, si, ds, last_text
    logd "a constant", dx, ax

    ; Loading
    LOAD_LIBRARY 'LIBONE.DLL'
    kernel GetModuleUsage, [library]
    log "usage", ax
    kernel FreeLibrary, [library]
    kernel GetModuleUsage, [module]
    log "usage", ax
    LOAD_LIBRARY 'LIBTWO.DLL'
    kernel GetModuleUsage, [library]
    log "usage", ax
    kernel GetModuleUsage, [module]
    log "usage of LIBONE", ax
    kernel GetExePtr, [library]
    sub ax, [library]
    log "a library without data gives its module", ax
    mov es, [library]
    log " flags", word [es:0x0c]
    ADDRESS [library], 'FIXED'
    call far [procedure]
    mov si, ax
    and ax, 7
    log " its fixed handle & 7", ax
    log " flags", dx
    kernel GlobalLock, si
    cmp dx, si
    sete al
    mov ah, 0
    log " its selector is the handle", ax
    kernel GlobalFree, si
    log " GlobalFree", ax
    FILE_NAME [library]
    ADDRESS [library], 'COUNTTWICE'
    call far [procedure]
    log " gives", ax
    LOAD_LIBRARY 'C:\NOWHERE\LIBTWO.DLL'
    kernel FreeLibrary, [library]
    note "FreeLibrary"
    kernel FreeLibrary, [library]
    MODULE_HANDLE 'LIBTWO'
    kernel GetModuleUsage, [module]
    log "usage of LIBONE", ax
    LOAD_LIBRARY 'LIBTWO'
    LOAD_LIBRARY 'NOTHERE.DLL'
    LOAD_LIBRARY 'C:\NOWHERE\NOTHERE.DLL'
    LOAD_LIBRARY 'WIN.INI'
    LOAD_LIBRARY 'LIBBAD.DLL'
    MODULE_HANDLE 'LIBBAD'
    kernel SetErrorMode, 0x8000
    LOAD_LIBRARY 'LIBMISS.DLL'
    MODULE_HANDLE 'LIBMISS'
    kernel SetErrorMode, 0
    LOAD_LIBRARY 'MODULES.EXE'

    ; Segments that are loaded late, and thrown out
    kernel GlobalCompact, dword -1
    MOV_SEGMENT ax, 2
    mov si, ax
    lar ax, si
    log "segment 2 before", ax
    kernel IsBadCodePtr, si, word 0
    LOADED_BY "IsBadCodePtr"
    kernel IsBadCodePtr, si, word 0x4000
    LOADED_BY "IsBadCodePtr past its end"
    kernel IsBadReadPtr, si, word 0, 2
    LOADED_BY "IsBadReadPtr"
    kernel IsBadReadPtr, si, word 0x4000, 2
    LOADED_BY "IsBadReadPtr past its end"
    kernel IsBadWritePtr, si, word 0, 2
    LOADED_BY "IsBadWritePtr"
    kernel IsBadHugeReadPtr, si, word 0, dword 2
    LOADED_BY "IsBadHugeReadPtr"
    kernel IsBadStringPtr, si, word text_in_2, 80
    LOADED_BY "IsBadStringPtr"
    kernel lstrlen, si, word text_in_2
    LOADED_BY "lstrlen"
    kernel lstrcpy, ds, word buffer, si, word text_in_2
    sub ax, buffer
    LOADED_BY "lstrcpy"
    logs " the text", ds, word buffer
    kernel hmemcpy, ds, word buffer, si, word text_in_2, dword 4
    mov ax, [buffer]
    LOADED_BY "hmemcpy"
    kernel AddAtom, si, word text_in_2
    test ax, ax
    setnz al
    mov ah, 0
    LOADED_BY "AddAtom"
    kernel GlobalHandle, si
    sub ax, si
    LOADED_BY "GlobalHandle of its selector"
    lea bx, [si - 1]
    kernel GlobalHandle, bx
    sub ax, si
    LOADED_BY "GlobalHandle of its handle"
    kernel GlobalHandle, cs
    mov bx, cs
    sub ax, bx
    LOADED_BY "GlobalHandle of a loaded one"
    kernel GetCodeHandle, si, word 0
    sub ax, si
    LOADED_BY "GetCodeHandle"
    kernel GetCodeInfo, si, word 0, ds, word buffer
    LOADED_BY "GetCodeInfo"
    kernel MakeProcInstance, si, word 0, [instance]
    mov [thunk], ax
    mov [thunk + 2], dx
    test dx, dx
    setnz al
    mov ah, 0
    LOADED_BY "MakeProcInstance"
    kernel FreeProcInstance, dword [thunk]
    kernel GlobalSize, si
    LOADED_BY "GlobalSize"
    CALL_SEGMENT 2, in_segment_2
    log "a call loads it", ax
    lar ax, si
    log "segment 2 after", ax
    kernel GlobalFlags, si
    log "its flags", ax
    kernel GlobalCompact, dword -1
    lar ax, si
    log "GlobalCompact(-1) keeps it", ax
    kernel GlobalReAlloc, si, dword 0, 2
    lar ax, si
    log "thrown out", ax
    kernel GlobalFlags, si
    log "its flags", ax
    CALL_SEGMENT 2, in_segment_2
    log "called again", ax
    CALL_IMPORT LIBONE, 5
    log "LIBONE's segment 3", ax
    CALL_IMPORT LIBONE, 6
    log "through its entry table", ax
    ADDRESS [module], 'INTHREE'
    push word [procedure + 2]
    kernel GlobalReAlloc, [procedure + 2], dword 0, 2
    pop ax
    lar ax, ax
    log "thrown out", ax
    call far [procedure]
    log " gives", ax
    MOV_SEGMENT ax, 1
    kernel GlobalFlags, ax
    log "flags of segment 1", ax
    kernel GetCodeHandle, cs, word start
    or ax, 1
    mov bx, cs
    sub ax, bx
    log "GetCodeHandle", ax
    sub dx, bx
    log "its segment", dx
    mov dword [buffer], 0xcccccccc
    mov dword [buffer + 4], 0xcccccccc
    mov dword [buffer + 8], 0xcccccccc
    mov dword [buffer + 12], 0xcccccccc
    kernel GetCodeInfo, cs, word start, ds, word buffer
    call log_code_info
    kernel GetCodeInfo, [module], 3, ds, word buffer
    call log_code_info

    ; Instances
    ADDRESS 0, 'INTWO'
    kernel MakeProcInstance, dword [procedure], [instance]
    mov [thunk], ax
    mov [thunk + 2], dx
    mov es, dx
    mov bx, ax
    logm "thunk", es, bx, 1
    mov ax, [es:bx + 1]
    mov cx, ds
    sub ax, cx
    log " its data segment", ax
    note " looked through"
    kernel GetCodeHandle, dword [thunk]
    mov si, dx
    kernel GetCodeHandle, dword [procedure]
    sub si, dx
    log " GetCodeHandle", si
    kernel GetCodeInfo, dword [thunk], ds, word buffer
    call log_code_info
    inc word [thunk]
    kernel GetCodeInfo, dword [thunk], ds, word buffer
    dec word [thunk]
    log " GetCodeInfo of what is not its start", ax
    push ds
    push word 0
    pop ds
    call far [ss:thunk]
    pop ds
    log "call through it", ax
    kernel MakeProcInstance, dword [procedure], [instance]
    sub ax, [thunk]
    log "the next one is after", ax
    kernel FreeProcInstance, dword [thunk]
    kernel MakeProcInstance, dword [procedure], [instance]
    sub ax, [thunk]
    log "a free one is used again", ax
    TEXT 'some text'
    mov si, last_text
    mov ax, 10
    kernel GetInstanceData, [instance], si, 10
    log "GetInstanceData", ax
    logs " gives", ds, si
    note "end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 3
value: dw 0x1234
instance: dw 0
library: dw 0
module: dw 0
procedure: dw 0, 0
thunk: dw 0, 0
buffer: times 100 db 0
MODULE_END
