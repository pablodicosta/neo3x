; SPDX-License-Identifier: GPL-2.0-or-later
; .INI files: reading, writing, and what is left of a file's text.
%define MODULE 'SETTINGS'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro READ 3-4 100             ; section, key, default, room
    TEXT %1
    mov si, last_text
    TEXT %2
    mov di, last_text
    TEXT %3
    kernel GetPrivateProfileString, ds, si, ds, di, ds, last_text, ds, word buffer, %4, ds, word ini
    log %strcat('[', %1, '] ', %2), ax
    logs " value", ds, word buffer
%endmacro
%macro READ_KEYS 2              ; section, room
    TEXT %1
    kernel GetPrivateProfileString, ds, last_text, dword 0, ds, word none, ds, word buffer, %2, ds, word ini
    log %strcat('keys of [', %1, '] ', %str(%2)), ax
    logm " list", ds, word buffer, 40
%endmacro
%macro READ_NUMBER 1-2 7        ; key, default
    TEXT 'Numbers'
    mov si, last_text
    TEXT %1
    kernel GetPrivateProfileInt, ds, si, ds, last_text, %2, ds, word ini
    log %strcat('number ', %1), ax
%endmacro
%macro READ_BAD 4               ; name, section, key, default: from WIN.INI
    mov dword [buffer], 'same'
    mov byte [buffer + 4], 0
    kernel GetProfileString, %2, %3, %4, ds, word buffer, 100
    log %1, ax
    logs " value", ds, word buffer
%endmacro
%macro WRITE_KEY 3              ; section, key, value
    TEXT %1
    mov si, last_text
    TEXT %2
    mov di, last_text
    TEXT %3
    kernel WritePrivateProfileString, ds, si, ds, di, ds, last_text, ds, word ini
    log %strcat('write [', %1, '] ', %2, '=', %3), ax
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    call make_file

    READ 'Text', 'plain', 'default'
    READ 'text', 'PLAIN', 'default'
    READ ' Text ', ' plain ', 'default'
    READ 'Text', 'blanks', 'default'
    READ 'Text', 'indented', 'default'
    READ 'Text', 'quoted', 'default'
    READ 'Text', 'single', 'default'
    READ 'Text', 'half', 'default'
    READ 'Text', 'empty', 'default'
    READ 'Text', 'missing', 'default'
    READ 'Text', 'missing', '  spaced  '
    READ 'Text', 'missing', '"quoted"'
    READ 'Text', 'equal', 'default'
    READ 'Text', 'comment', 'default'
    READ 'Text', ';comment', 'default'
    READ 'Text', 'twice', 'default'
    READ 'Text', 'later', 'default'
    READ 'Nothing', 'plain', 'default'
    READ 'Spaced', 'key', 'default'
    READ 'Tail', 'key', 'default'
    READ 'Text', 'plain', 'default', 4
    READ 'Text', 'plain', 'default', 1
    READ 'Text', 'plain', 'default', 0
    READ_KEYS 'Keys', 100
    READ_KEYS 'Keys', 10
    READ_KEYS 'Nothing', 100
    kernel GetPrivateProfileString, dword 0, dword 0, ds, word none, ds, word buffer, 100, ds, word ini
    log "sections", ax

    READ_NUMBER 'ten'
    READ_NUMBER 'minus'
    READ_NUMBER 'hex'
    READ_NUMBER 'x'
    READ_NUMBER 'words'
    READ_NUMBER 'after'
    READ_NUMBER 'large'
    READ_NUMBER 'plus'
    READ_NUMBER 'nothing'
    READ_NUMBER 'missing'
    READ_NUMBER 'missing', -3

    ; Writing: the file after each group. (3.1 changes its copy of the file
    ; when it reads a value with blanks at its end, so the copy goes first.)
    kernel WritePrivateProfileString, dword 0, dword 0, dword 0, ds, word ini
    log "drop the copy", ax
    WRITE_KEY 'Text', 'plain', 'changed'
    WRITE_KEY 'text', 'NEW', 'one'
    WRITE_KEY 'Added', 'key', 'value'
    ; KRNL386 reads the file again when its time is not the one that it
    ; remembers, which happens when a second ends just then, and removes such
    ; blanks. So they are there for one listing only.
    WRITE_KEY 'Keys', 'fourth', '  4  '
    call show_file
    WRITE_KEY 'Keys', 'fourth', '4'
    READ 'Text', 'plain', 'default'
    READ 'Added', 'key', 'default'
    TEXT 'Keys'
    mov si, last_text
    TEXT 'second'
    kernel WritePrivateProfileString, ds, si, ds, last_text, dword 0, ds, word ini
    log "delete a key", ax
    kernel WritePrivateProfileString, ds, si, ds, last_text, dword 0, ds, word ini
    log "delete it again", ax
    TEXT 'Numbers'
    kernel WritePrivateProfileString, ds, last_text, dword 0, dword 0, ds, word ini
    log "delete a section", ax
    call show_file
    TEXT 'C:\NOWHERE\A.INI'
    mov di, last_text
    TEXT 'x'
    kernel WritePrivateProfileString, ds, last_text, ds, last_text, ds, last_text, ds, di
    log "write in a missing directory", ax
    kernel GetPrivateProfileInt, ds, last_text, ds, last_text, 5, ds, di
    log "read there", ax

    ; A name without a directory is in C:\WINDOWS
    TEXT 'NEO3XT.INI'
    mov di, last_text
    kernel WritePrivateProfileString, ds, word ini, ds, word ini, ds, word ini, ds, di
    log "write in the Windows directory", ax
    TEXT 'C:\WINDOWS\NEO3XT.INI'
    mov dx, last_text
    call show_other
    mov ah, 0x41
    int 0x21

    ; WIN.INI
    TEXT 'windows'
    mov si, last_text
    TEXT 'Neo3xTest'
    mov di, last_text
    TEXT 'abc'
    kernel WriteProfileString, ds, si, ds, di, ds, last_text
    log "WriteProfileString", ax
    kernel GetProfileString, ds, si, ds, di, ds, word none, ds, word buffer, 100
    log "GetProfileString", ax
    logs " value", ds, word buffer
    kernel GetProfileInt, ds, si, ds, di, 9
    log "GetProfileInt", ax
    kernel WriteProfileString, ds, si, ds, di, dword 0
    log "delete it", ax
    kernel GetProfileInt, ds, si, ds, di, 9
    log "GetProfileInt", ax
    TEXT 'intl'
    mov si, last_text
    TEXT 'sCountry'
    kernel GetProfileString, ds, si, ds, last_text, ds, word none, ds, word buffer, 100
    logs "sCountry", ds, word buffer

    ; Null and bad pointers. A default of 0 leaves the buffer as it was.
    mov di, last_text           ; sCountry
    READ_BAD "no section", dword 0, {ds, di}, {ds, word none}
    READ_BAD "no section, no key", dword 0, dword 0, {ds, word none}
    READ_BAD "a bad section", {word 0x1237, word 0}, {ds, di}, {ds, word none}
    READ_BAD "a bad default", {ds, si}, {ds, di}, {word 0x1237, word 0}
    READ_BAD "no default, a value", {ds, si}, {ds, di}, dword 0
    READ_BAD "no default, no value", {ds, si}, {ds, word none}, dword 0
    kernel GetProfileInt, dword 0, ds, di, 5
    log "GetProfileInt without a section", ax
    kernel GetProfileInt, ds, si, dword 0, 5
    log "GetProfileInt without a key", ax
    kernel GetPrivateProfileInt, ds, si, ds, di, 5, dword 0
    log "GetPrivateProfileInt without a file", ax
    kernel WritePrivateProfileString, ds, si, ds, di, ds, si, dword 0
    log "writing without a file", ax

    ; A program changes the files itself, as Notepad does, after KERNEL has read
    ; them. Their time is another one then.
    call make_file
    WRITE_KEY 'Text', 'plain', 'by KERNEL'
    call make_file
    mov dx, ini
    call set_time
    READ 'Text', 'plain', 'default'
    WRITE_KEY 'Added', 'key', 'value'
    call show_file
    TEXT 'C:\WINDOWS\WIN.INI'
    mov dx, last_text
    mov ax, 0x3d02
    int 0x21
    mov bx, ax
    mov ax, 0x4202
    xor cx, cx
    xor dx, dx
    int 0x21
    mov dx, addition
    mov cx, addition.end - addition
    mov ah, 0x40
    int 0x21
    mov ah, 0x3e
    int 0x21
    TEXT 'C:\WINDOWS\WIN.INI'
    mov dx, last_text
    call set_time
    TEXT 'Neo3xAddition'
    mov si, last_text
    TEXT 'key'
    mov di, last_text
    kernel GetProfileString, ds, si, ds, di, ds, word none, ds, word buffer, 100
    logs "a section added to WIN.INI", ds, word buffer
    kernel WriteProfileString, dword 0, dword 0, dword 0
    kernel GetProfileString, ds, si, ds, di, ds, word none, ds, word buffer, 100
    logs "after the copy is dropped", ds, word buffer
    kernel WriteProfileString, ds, si, dword 0, dword 0
    log "delete it", ax

    mov dx, ini
    mov ah, 0x41
    int 0x21
    note "end"
    mov ax, 0x4c00
    int 0x21

make_file:
    mov dx, ini
    xor cx, cx
    mov ah, 0x3c
    int 0x21
    mov bx, ax
    mov dx, text
    mov cx, text.end - text
    mov ah, 0x40
    int 0x21
    mov ah, 0x3e
    int 0x21
    ret

set_time:                       ; of the file DX: 1 January 1995, 12:00
    mov ax, 0x3d02
    int 0x21
    mov bx, ax
    mov ax, 0x5701
    mov cx, 12 << 11
    mov dx, (1995 - 1980) << 9 | 1 << 5 | 1
    int 0x21
    mov ah, 0x3e
    int 0x21
    ret

show_file:                      ; the file's lines
    mov dx, ini
show_other:
    pusha
    mov ax, 0x3d00
    int 0x21
    jc .failed
    mov bx, ax
    mov dx, content
    mov cx, content.end - content - 1
    mov ah, 0x3f
    int 0x21
    push ax
    mov ah, 0x3e
    int 0x21
    pop cx
    mov si, content
    add cx, si
    mov di, cx
    mov byte [di], 0
.line:
    mov bx, si
.next:
    cmp si, di
    jae .last
    lodsb
    cmp al, 10
    jne .next
    mov byte [si - 1], 0
    logs "|", ds, bx
    jmp .line
.last:
    cmp bx, di
    je .failed
    logs "|", ds, bx
.failed:
    popa
    ret

SEGMENT_AGAIN 2
ini: db 'C:\TEST.INI', 0
addition: db 13, 10, '[Neo3xAddition]', 13, 10, 'key=by hand', 13, 10
.end:
none: db 'none', 0
%define NL 13, 10
text:
    db 'before=1', NL
    db '[Text]', NL
    db 'plain=value', NL
    db 'blanks =  a b  ', NL
    db '   indented=yes', NL
    db 'quoted="  q  "', NL
    db "single='it'", NL
    db 'half="abc', NL
    db 'empty=', NL
    db 'equal=a=b', NL
    db ';comment=c', NL
    db 'no equal sign', NL
    db 'twice=1', NL
    db 'twice=2', NL
    db NL
    db NL
    db '[Keys]', NL
    db 'first=1', NL
    db ';hidden=1', NL
    db 'second=2', NL
    db 'third=3', NL
    db NL
    db '[ Spaced ]', NL
    db 'key=1', NL
    db '[Tail] ; after', NL
    db 'key=tail', NL
    db '[Numbers]', NL
    db 'ten=10', NL
    db 'minus=-5', NL
    db 'hex=0x1F', NL
    db 'x=x5', NL
    db 'words=abc', NL
    db 'after=42abc', NL
    db 'large=99999', NL
    db 'plus=+7', NL
    db 'nothing=', NL
    db '[Text]', NL
    db 'later=1', NL
.end:
buffer: times 200 db 0
content: times 1500 db 0
.end:
MODULE_END
