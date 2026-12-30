; SPDX-License-Identifier: GPL-2.0-or-later
; Files, through KERNEL and through INT 21h.
%define MODULE 'FILES'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

; INT 21h with AX (and DX = a string); logs the carry flag and AX, or that it worked.
%macro dos 2-3
    %if %0 = 3
        TEXT %3
        mov dx, last_text
    %endif
    mov ax, %2
    int 0x21
    pushf
    jnc %%fine
    log %strcat(%1, ' error'), ax
    jmp %%done
%%fine:
    note %strcat(%1, ' works')
%%done:
    popf
%endmacro
%macro OPEN_FILE 2              ; name, style
    TEXT %1
    kernel OpenFile, ds, last_text, ds, word reopen, %2
    log %strcat('OpenFile ', %1, ' ', %str(%2)), ax
%endmacro
%macro log_reopen 0
    logm "length, disk, error", ds, word reopen, 4
    logs "path", ds, word reopen + 8
%endmacro

OF_READ     equ 0
OF_READWRITE equ 2
OF_PARSE    equ 0x100
OF_DELETE   equ 0x200
OF_VERIFY   equ 0x400
OF_CREATE   equ 0x1000
OF_EXIST    equ 0x4000
OF_REOPEN   equ 0x8000

start:
    kernel InitTask
    kernel WaitEvent, 0

    ; Drive and directory
    dos "get drive", 0x1900
    mov ah, 0
    log "drive", ax
    mov dl, 0
    mov si, buffer
    dos "get directory", 0x4700
    logs "directory", ds, word buffer
    dos "version", 0x3000
    dos "make directory", 0x3900, 'C:\FTEST'
    dos "make it again", 0x3900, 'C:\FTEST'
    dos "change directory", 0x3b00, '\FTEST'
    mov dl, 0
    mov si, buffer
    dos "get directory", 0x4700
    logs "directory", ds, word buffer
    dos "change to a missing directory", 0x3b00, 'C:\NOWHERE'

    ; Through DOS
    xor cx, cx
    dos "create", 0x3c00, 'one.txt'
    mov bx, ax
    log "handle", ax
    TEXT 'Hello, files'
    mov dx, last_text
    mov cx, 12
    dos "write", 0x4000
    log "written", ax
    xor cx, cx
    mov dx, 7
    dos "seek", 0x4200
    logd "position", dx, ax
    mov dx, buffer
    mov cx, 100
    dos "read", 0x3f00
    log "bytes", ax
    logm "read", ds, word buffer, 5
    dos "read at the end", 0x3f00
    log "bytes", ax
    mov cx, 0x6000
    mov dx, 0x18c5
    dos "set time", 0x5701
    mov cx, 0
    mov dx, 0
    dos "get time", 0x5700
    log "time", cx
    log "date", dx
    dos "device information", 0x4400
    log "information", dx
    dos "duplicate", 0x4500
    mov si, ax
    dos "close", 0x3e00
    dos "close it again", 0x3e00
    mov bx, si
    mov cx, 0xffff
    mov dx, 0xfffe
    dos "seek by the duplicate", 0x4202
    logd "position", dx, ax
    mov cx, 0
    dos "truncate", 0x4000
    xor dx, dx
    dos "seek to the end", 0x4202
    logd "position", dx, ax
    dos "close", 0x3e00
    dos "open a missing file", 0x3d00, 'nothing.txt'
    dos "open in a missing directory", 0x3d00, 'C:\NOWHERE\nothing.txt'
    dos "open for reading", 0x3d00, 'C:\ftest\ONE.TXT'
    mov bx, ax
    mov cx, 1
    dos "write to it", 0x4000
    dos "close", 0x3e00
    mov cx, 0
    dos "create new", 0x5b00, 'one.txt'
    dos "attributes", 0x4300, 'one.txt'
    log "attributes", cx
    mov cx, 1
    dos "make it read-only", 0x4301, 'one.txt'
    dos "open for writing", 0x3d01, 'one.txt'
    dos "delete", 0x4100, 'one.txt'
    mov cx, 0x20
    dos "make it writable", 0x4301, 'one.txt'
    TEXT 'two.dat'
    mov di, last_text
    push ds
    pop es
    dos "rename", 0x5600, 'one.txt'
    dos "rename a missing file", 0x5600, 'one.txt'
    dos "delete a missing file", 0x4100, 'one.txt'

    ; Find first and next
    xor cx, cx
    dos "create", 0x3c00, 'three.txt'
    mov bx, ax
    mov ah, 0x3e
    int 0x21
    xor cx, cx
    dos "create", 0x3c00, 'verylongname.extension'
    mov bx, ax
    mov ah, 0x3e
    int 0x21
    dos "make directory", 0x3900, 'SUB'
    dos "make directory", 0x3900, 'SUB\DEEPER'
    dos "remove one that is not empty", 0x3a00, 'SUB'
    mov dx, transfer
    mov ah, 0x1a
    int 0x21
    mov ah, 0x2f
    int 0x21
    sub bx, transfer
    log "transfer area", bx
%macro FIND 2
    xor di, di
    mov cx, %2
    dos %strcat('find ', %1, ' ', %str(%2)), 0x4e00, %1
%%next:
    jc %%done
    ; the order of a directory is not fixed: count, and add up the names
    call add_up
    mov ah, 0x4f
    int 0x21
    jmp %%next
%%done:
    log "last error", ax
    log "names", di
    log "their sum", word [sum]
    mov word [sum], 0
%endmacro
    FIND '*.*', 0
    FIND '*.*', 0x10
    FIND '*.TXT', 0
    FIND 't??.*', 0
    FIND 'NOTHING.*', 0
    FIND 'C:\*.*', 8
    dos "open", 0x3d02, 'two.dat'
    mov bx, ax
    mov cx, 0x6000
    mov dx, 0x18c5
    dos "set time", 0x5701
    dos "close", 0x3e00
    mov cx, 0
    dos "find two.dat", 0x4e00, 'two.dat'
    logm "attributes", ds, word transfer + 0x15, 1
    logm "time, date, size", ds, word transfer + 0x16, 8
    logs "name", ds, word transfer + 0x1e
    ; What is left in AX
    mov ax, 0x4e77
    int 0x21
    log "AX after a find", ax
    mov cx, 0x10
    dos "find all", 0x4e00, '*.*'
    mov ax, 0x4f77
    int 0x21
    log "AX after the next find", ax
    mov dl, 0
    mov si, buffer
    mov ax, 0x4777
    int 0x21
    log "AX after get directory", ax
    dos "remove directory", 0x3a00, 'SUB\DEEPER'
    dos "remove directory", 0x3a00, 'SUB'
    push ds
    pop es
    TEXT '..\ftest\.\two.dat'
    mov si, last_text
    mov di, buffer
    dos "full name", 0x6000
    logs "name", ds, word buffer
    TEXT 'new.txt'
    mov si, last_text
    mov bx, 0x42
    mov cx, 0
    mov dx, 0x10
    dos "extended open", 0x6c00
    log "action", cx
    mov bx, ax
    mov ah, 0x3e
    int 0x21
    TEXT 'new.txt'
    mov si, last_text
    mov bx, 0x40
    mov dx, 1
    dos "extended open", 0x6c00
    log "action", cx
    mov bx, ax
    mov ah, 0x3e
    int 0x21
    mov dl, 3
    dos "space", 0x3600
    log "bytes in a sector", cx

    ; OpenFile
    OPEN_FILE 'opened.txt', OF_READ
    log_reopen
    OPEN_FILE 'opened.txt', OF_CREATE
    log_reopen
    mov [file], ax
    TEXT 'From KERNEL'
    kernel _lwrite, [file], ds, last_text, 11
    log "_lwrite", ax
    kernel _llseek, [file], dword 5, 0
    logd "_llseek", dx, ax
    kernel _llseek, [file], dword -2, 1
    logd "_llseek by -2", dx, ax
    kernel _lread, [file], ds, word buffer, 100
    log "_lread", ax
    logm "read", ds, word buffer, 8
    kernel _lclose, [file]
    log "_lclose", ax
    kernel _lclose, [file]
    log "_lclose again", ax
    OPEN_FILE 'opened.txt', OF_READ
    kernel _lclose, ax
    mov ax, [reopen + 4]
    or ax, [reopen + 6]
    test ax, ax
    setnz al
    mov ah, 0
    log "time in the structure", ax
    OPEN_FILE 'other name', OF_REOPEN
    log_reopen
    kernel _lclose, ax
    xor word [reopen + 6], 0x20
    OPEN_FILE 'opened.txt', OF_REOPEN | OF_VERIFY
    OPEN_FILE 'opened.txt', OF_EXIST
    OPEN_FILE '..\ftest\.\new.txt', OF_PARSE
    log_reopen
    OPEN_FILE 'WIN.INI', OF_EXIST
    log_reopen
    OPEN_FILE 'gdi.exe', OF_EXIST
    log_reopen
    OPEN_FILE 'C:\NOWHERE\X', OF_READ
    log_reopen
    OPEN_FILE 'opened.txt', OF_DELETE
    OPEN_FILE 'opened.txt', OF_EXIST
    log_reopen
    TEXT 'win.ini'
    kernel _lopen, ds, last_text, 0
    log "_lopen does not search", ax
    TEXT 'made.txt'
    kernel _lcreat, ds, last_text, 0
    log "_lcreat", ax
    mov [file], ax
    kernel _hwrite, [file], ds, word 0, dword 100
    logd "_hwrite", dx, ax
    kernel _llseek, [file], dword 0, 0
    kernel _hread, [file], ds, word buffer, dword 50
    logd "_hread", dx, ax
    kernel _lread, 77, ds, word buffer, 100
    log "_lread of no file", ax
    kernel _lclose, [file]
    TEXT 'made.txt'
    kernel DeletePathname, ds, last_text
    log "DeletePathname", ax
    kernel DeletePathname, ds, last_text
    log "DeletePathname again", ax

    ; Temporary files
    TEXT 'abcd'
    kernel GetTempFileName, 0, ds, last_text, 0x12ab, ds, word buffer
    log "GetTempFileName", ax
    logs "name", ds, word buffer
    kernel GetTempFileName, 0x43 | 0x80, ds, last_text, 0x12ab, ds, word buffer
    logs "TF_FORCEDRIVE", ds, word buffer
    kernel GetTempFileName, 0, ds, last_text, 0, ds, word buffer
    test ax, ax
    setnz al
    mov ah, 0
    log "a number of its own", ax
    mov dx, buffer
    dos "delete it", 0x4100

    ; FileCDR: what programs that watch files are told
    MOV_SEGMENT ax, 1
    kernel FileCDR, ax, word changed
    log "FileCDR", ax
    xor cx, cx
    dos "create", 0x3c00, 'watched.txt'
    mov bx, ax
    dos "close", 0x3e00
    mov cx, 0x20
    dos "set attributes", 0x4301, 'watched.txt'
    push ds
    pop es
    TEXT 'renamed.txt'
    mov di, last_text
    dos "rename", 0x5600, 'watched.txt'
    dos "make directory", 0x3900, 'WATCHED'
    dos "remove directory", 0x3a00, 'WATCHED'
    dos "delete", 0x4100, 'renamed.txt'
    dos "delete", 0x4100, 'renamed.txt'
    kernel FileCDR, dword 0
    log "FileCDR", ax
    dos "delete", 0x4100, 'two.dat'

    ; Reading a sector leaves the flags on the stack.
    push ds
    mov bx, transfer            ; no drive has this letter
    mov ax, 25
    mov cx, 1
    xor dx, dx
    mov [sum], sp               ; it changes SI and DI
    int 0x25
    setc al
    sub [sum], sp
    popf
    pop ds
    mov ah, 0
    log "sector of drive Z: failed", ax
    log " bytes left on the stack", word [sum]
    ; What Windows Setup asks for
    mov bx, 0x1234
    mov dx, 0x1234
    dos "code page", 0x6601
    log "active", bx
    log "the system's", dx
    mov bx, 437
    mov dx, 437
    dos "set the same code page", 0x6602
    push ds
    pop es
    mov si, buffer
    mov di, reopen
    xor bx, bx
    xor cx, cx
    dos "first drive of a network", 0x5f02
    note "end"
    mov ax, 0x4c00
    int 0x21

changed:                        ; pascal (AX of the function, path)
    push bp
    mov bp, sp
    push ds
    push es
    pusha
    log "changed", word [bp + 10]
    les di, [bp + 6]
    logs " path", es, di
    popa
    pop es
    pop ds
    pop bp
    retf 6

add_up:                         ; adds the letters of the name found
    pusha
    mov si, transfer + 0x1e
    xor ah, ah
.next:
    lodsb
    add [sum], ax
    test al, al
    jnz .next
    popa
    inc di
    ret

SEGMENT_AGAIN 2
file: dw 0
sum: dw 0
transfer: times 44 db 0
reopen: times 136 db 0
buffer: times 144 db 0
MODULE_END
