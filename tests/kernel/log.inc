; SPDX-License-Identifier: GPL-2.0-or-later
; The log of a test program: lines of `name=value` in C:\RESULT.TXT, which
; the program's other tasks and libraries write too. Every line opens, extends
; and closes the file, so nothing is lost when a program is ended.
; Include it once in each segment that logs. All registers and flags survive.
;
;   log  "name", ax                 a word: register, constant, or word [memory]
;   logd "name", dx, ax             a double word
;   logs "name", es, di             a string, up to its zero
;   logm "name", es, di, 16         bytes
;   note "text"                     the text alone

%macro log 2
    push %2
    call log_word
    db %1, '=', 0
%endmacro
%macro logd 3
    push %2
    push %3
    call log_long
    db %1, '=', 0
%endmacro
%macro logs 3
    push %2
    push %3
    call log_string
    db %1, '=', 0
%endmacro
%macro logm 4
    push %2
    push %3
    push %4
    call log_memory
    db %1, '=', 0
%endmacro
%macro note 1
    call log_note
    db %1, 0
%endmacro

LOG_BUFFER equ 400
; The frame below BP: DI, SI, ..., AX, ES, DS, flags, then the return address
; and the arguments.
%macro LOG_ENTER 0
    pushf
    push ds
    push es
    pusha
    mov bp, sp
    sub sp, LOG_BUFFER
    push ss
    pop es
    mov di, sp
    cld
    mov si, [bp + 22]           ; the name, behind the call
%%name:
    cs lodsb
    test al, al
    jz %%done
    stosb
    jmp %%name
%%done:
    mov [bp + 22], si
%endmacro
%macro LOG_LEAVE 1              ; bytes of arguments
    call log_line
    mov sp, bp
    %if %1
        mov ax, [bp + 22]       ; the return address moves over the arguments
        mov [bp + 22 + %1], ax
        mov ax, [bp + 20]
        mov [bp + 20 + %1], ax
    %endif
    popa
    pop es
    pop ds
    %if %1
        add sp, %1              ; the flags moved too; they come from there
    %endif
    popf
    ret
%endmacro

log_word:
    LOG_ENTER
    mov ax, [bp + 24]
    call log_hex_word
    LOG_LEAVE 2
log_long:
    LOG_ENTER
    mov ax, [bp + 26]
    call log_hex_word
    mov ax, [bp + 24]
    call log_hex_word
    LOG_LEAVE 4
log_note:
    LOG_ENTER
    LOG_LEAVE 0
log_string:
    LOG_ENTER
    lds si, [bp + 24]
    mov cx, 200
.next:
    lodsb
    test al, al
    jz .done
    cmp al, ' '
    jb .escape
    cmp al, '~'
    ja .escape
    stosb
    loop .next
    jmp .done
.escape:
    push ax
    mov al, '\'
    stosb
    pop ax
    call log_hex_byte
    loop .next
.done:
    LOG_LEAVE 4
log_memory:
    LOG_ENTER
    lds si, [bp + 26]
    mov cx, [bp + 24]
.next:
    lodsb
    call log_hex_byte
    loop .next
    LOG_LEAVE 6

log_hex_word:
    push ax
    mov al, ah
    call log_hex_byte
    pop ax
log_hex_byte:
    push ax
    shr al, 4
    call .digit
    pop ax
    and al, 15
.digit:
    add al, '0'
    cmp al, '9'
    jbe .store
    add al, 'A' - '0' - 10
.store:
    stosb
    ret

log_file: db 'C:\RESULT.TXT', 0
log_line:                       ; writes ES:SP + 2 up to ES:DI
    mov ax, 0x0a0d
    stosw
%ifdef DEBUG_PORT                ; also to QEMU's debug port, while it runs
    mov si, sp
    add si, 2
.debug:
    ss lodsb
    out 0xe9, al
    cmp si, di
    jb .debug
%endif
    push cs
    pop ds
    mov dx, log_file
    mov ax, 0x3d01
    int 0x21
    jnc .opened
    xor cx, cx
    mov ah, 0x3c
    int 0x21
    jc .failed
.opened:
    mov bx, ax
    xor cx, cx
    xor dx, dx
    mov ax, 0x4202
    int 0x21
    push ss
    pop ds
    mov dx, sp
    add dx, 2
    mov cx, di
    sub cx, dx
    mov ah, 0x40
    int 0x21
    mov ah, 0x3e
    int 0x21
.failed:
    ret
