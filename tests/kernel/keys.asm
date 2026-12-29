; SPDX-License-Identifier: GPL-2.0-or-later
; KEYBOARD's tables, for a US keyboard: its functions with everything they can be asked.
%define MODULE 'KEYS'
%include "ne.inc"
%include "kernel.inc"
%include "drivers.inc"
MODULE_REFERENCE KEYBOARD, 'KEYBOARD'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

; Asks `%2...` with SI = 0 to 255 and logs the words, eight or sixteen a line.
%macro WORDS 2+                 ; title, code that leaves the word in AX
    note %1
    xor si, si
    mov di, table
%%next:
    %2
    push ds
    pop es
    stosw
    inc si
    cmp si, 256
    jb %%next
    mov cx, 512
    call log_table
%endmacro
%macro KEYSTATES 1-*            ; title, keys that are down (or +100h: locked)
    %if %0 > 1
        TABLE_OF %{2:-1}
    %else
        TABLE_OF 0
    %endif
    call ask_characters
    note %1
    mov cx, 1024
    call log_table
%endmacro
; How many bytes a function takes
%macro TAKES 1-*                ; function, arguments
    mov [before], sp
    times 6 push word 0
    mov [pushed], sp
    keyboard %{1:-1}
    mov [result], ax
    mov ax, sp
    mov sp, [before]
    sub ax, [pushed]
    log %strcat(%str(%1), ': bytes left over'), ax
%endmacro
; And what it returns
%macro ASK 1-*
    TAKES %{1:-1}
    log " AX", word [result]
%endmacro

; The locks that the BIOS knows of: 10h Scroll Lock, 20h Num Lock, 40h Caps Lock
%macro LOCKS 1                  ; title
    call bios_locks
    log %1, ax
%endmacro
%macro LOCK 2-*                 ; key, those that are locked in the table of states
    TABLE_OF %{2:-1}
    keyboard ToAscii, %1, 0, ds, word state, ds, word characters, 0
    LOCKS %strcat(%str(%1), ', locked: ', %str(%{2:-1}))
%endmacro
%macro TABLE_OF 0-*             ; keys that are down (or +100h: locked)
    push ds
    pop es
    mov di, state
    mov cx, 128
    xor ax, ax
    rep stosw
    %rep %0
        %if (%1) & 0x100
            mov byte [state + ((%1) & 0xff)], 1
        %elif %1
            mov byte [state + (%1)], 0x80
        %endif
        %rotate 1
    %endrep
%endmacro
; The keys with which ToAscii tells the BIOS that Caps Lock is on
%macro LOCKING_KEYS 2-*         ; title, keys that are down
    note %1
    xor si, si
%%next:
    TABLE_OF 0
    keyboard ToAscii, 0, 0, ds, word state, ds, word characters, 0
    TABLE_OF CAPITAL, %{2:-1}
    keyboard ToAscii, si, 0, ds, word state, ds, word characters, 0
    mov di, ax                  ; the number of characters
    call bios_locks
    test al, 0x40
    setnz al
    add ax, di                  ; 1: either a character or the locks
    cmp ax, 1
    je %%as_expected
    log " key", si
    log "  characters + locks", ax
%%as_expected:
    inc si
    cmp si, 256
    jb %%next
%endmacro

%macro NUM_LOCK_KEYS 3          ; title, locked before, locked then
    note %1
    xor si, si
%%next:
    TABLE_OF %2
    keyboard ToAscii, 0, 0, ds, word state, ds, word characters, 0
    call bios_locks
    mov bp, ax
    TABLE_OF %3
    keyboard ToAscii, si, 0, ds, word state, ds, word characters, 0
    call bios_locks
    cmp ax, bp
    je %%same
    log " key", si
%%same:
    inc si
    cmp si, 256
    jb %%next
%endmacro

SHIFT_KEY   equ 0x10
CONTROL_KEY equ 0x11
MENU_KEY    equ 0x12
CAPITAL     equ 0x114
NUMLOCK     equ 0x190
SCROLL      equ 0x191

start:
    kernel InitTask
    kernel WaitEvent, 0
    cld
    ASK Inquire, ds, word table
    logm " information", ds, word table, 8
    ASK GetKeyboardType, 0
    ASK GetKeyboardType, 1
    ASK GetKeyboardType, 2
    ASK GetKeyboardType, 3
    ASK GetKBCodePage
    ASK SetSpeed, -1
    ASK SetSpeed, 0x5f
    ASK SetSpeed, -1
    ASK ScreenSwitchEnable, 1

    WORDS "MapVirtualKey(key, 0): scan code", keyboard MapVirtualKey, si, 0
    WORDS "MapVirtualKey(scan code, 1): key", keyboard MapVirtualKey, si, 1
    WORDS "MapVirtualKey(key, 2): character", keyboard MapVirtualKey, si, 2
    keyboard MapVirtualKey, 0x41, 3
    log "MapVirtualKey(A, 3)", ax
    WORDS "VkKeyScan", keyboard VkKeyScan, si
    WORDS "OemKeyScan", call oem_key_scan

    ; Characters of Windows and of DOS
    call fill_table
    TAKES AnsiToOemBuff, ds, word table, ds, word table + 256, 256
    mov si, table + 256
    call log_256
    call fill_table
    TAKES OemToAnsiBuff, ds, word table, ds, word table + 256, 256
    mov si, table + 256
    call log_256
    TEXT 'ab', 0xe4, 0xdf, 0x80
    ASK AnsiToOem, ds, last_text, ds, word table
    logs " string", ds, word table
    ASK OemToAnsi, ds, word table, ds, word table
    logs " and back in its place", ds, word table

    KEYSTATES "ToAscii: key, count, characters"
    KEYSTATES "Shift", SHIFT_KEY
    KEYSTATES "Ctrl", CONTROL_KEY
    KEYSTATES "Ctrl+Shift", CONTROL_KEY, SHIFT_KEY
    KEYSTATES "Alt", MENU_KEY
    KEYSTATES "Ctrl+Alt", CONTROL_KEY, MENU_KEY
    KEYSTATES "Caps Lock", CAPITAL
    KEYSTATES "Caps Lock+Shift", CAPITAL, SHIFT_KEY
    KEYSTATES "Num Lock", NUMLOCK
    KEYSTATES "Num Lock+Shift", NUMLOCK, SHIFT_KEY
    mov word [table], 0x7777
    ASK ToAscii, 0x41, 0x801e, ds, word state, ds, word table, 0
    log " for a key that is released", word [table]

    ; ToAscii also tells the BIOS which locks are on.
    LOCKS "locks after that"
    LOCK 0x41, CAPITAL
    LOCK 0x90, CAPITAL
    LOCK 0x90, SCROLL
    LOCK 0x90, CAPITAL, SCROLL
    LOCK 0x90, NUMLOCK
    LOCK 0x90, 0
    LOCK 0x41, 0
    TABLE_OF CAPITAL
    keyboard ToAscii, 0x90, 0x8045, ds, word state, ds, word characters, 0
    LOCKS "for a key that is released"
    LOCKING_KEYS "keys with both or neither", 0
    LOCKING_KEYS "with Shift", SHIFT_KEY
    LOCKING_KEYS "with Ctrl", CONTROL_KEY
    LOCKING_KEYS "with Alt", MENU_KEY
    NUM_LOCK_KEYS "keys that turn Num Lock on", 0, NUMLOCK
    NUM_LOCK_KEYS "keys that turn it off", NUMLOCK, 0
    LOCK 0, 0

    ; Names of keys
    note "GetKeyNameText"
    xor si, si
.names:
    mov byte [table], 0
    mov dx, si
    keyboard GetKeyNameText, dx, 0, ds, word table, 40
    test ax, ax
    jz .no_name
    log "code", si
    logs " name", ds, word table
    mov bx, ax
    cmp byte [table + bx], 0
    je .no_name
    log " another length", ax
.no_name:
    inc si
    cmp si, 0x400
    jb .names
    keyboard GetKeyNameText, 0x1c, 0, ds, word table, 4
    log "cut to 4: length", ax
    logs " name", ds, word table
    note "end"
    mov ax, 0x4c00
    int 0x21

bios_locks:
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    mov al, [es:0x17]
    and ax, 0x70
    ret

oem_key_scan:                   ; the two words in one: the scan code, and the state times 100h
    keyboard OemKeyScan, si
    cmp dx, -1
    je .none
    mov ah, dl
    ret
.none:
    mov ax, -1
    ret

fill_table:                     ; 0 to 255
    push ds
    pop es
    mov di, table
    xor ax, ax
.next:
    stosb
    inc al
    jnz .next
    ret

; For all keys: the key, the count and two characters, of those that have any
ask_characters:
    push ds
    pop es
    mov di, table
    mov cx, 512
    xor ax, ax
    rep stosw
    xor si, si
    mov di, table
.next:
    mov dword [characters], 0
    keyboard MapVirtualKey, si, 0
    keyboard ToAscii, si, ax, ds, word state, ds, word characters, 0
    test ax, ax
    jz .none
    mov ah, al
    mov bx, si
    mov al, bl
    mov [di], ax
    mov ax, [characters]
    mov [di + 2], ax
    add di, 4
.none:
    inc si
    cmp si, 256
    jb .next
    ret

log_256:
    push si
    mov di, table
    push ds
    pop es
    mov cx, 128
    rep movsw
    pop si
    mov cx, 256
log_table:                      ; CX bytes, without lines that are all zero
    mov si, table
.line:
    push cx
    push ds
    pop es
    mov di, si
    mov cx, 16
    xor ax, ax
    repe scasw
    je .empty
    logm "", ds, si, 32
.empty:
    pop cx
    add si, 32
    sub cx, 32
    jnz .line
    ret

SEGMENT_AGAIN 2
before: dw 0
pushed: dw 0
result: dw 0
characters: dd 0
state: times 256 db 0
table: times 1024 db 0
MODULE_END
