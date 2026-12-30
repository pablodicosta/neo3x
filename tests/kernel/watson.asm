; SPDX-License-Identifier: GPL-2.0-or-later
; Dr. Watson runs while a program makes a mistake: he asks what the user did, and
; writes down what he found.
%define MODULE 'WATSON'
%include "session.inc"
    START_SESSION
    PROGRAM 'DRWATSON.EXE'
    TAKE_PICTURE 'watson'
    LATER 'choice', 'enter'     ; his own box
    LATER 'fault', 'enter'      ; and KERNEL's
    PROGRAM 'FAULTY.EXE p'
    PAUSE 40
    MOVE_ACTIVE 136, 160
    TYPE 'I only started it.'
    TAKE_PICTURE 'clues'        ; and then Esc, which leaves the clues out
    PAUSE 10
    TAKE_PICTURE 'after'
    note "the log"
    call copy_log
    END_SESSION

; Logs the lines of his log that hold one of these texts: others have addresses,
; the time and how much memory is free.
copy_log:
    mov dx, watson_log
    mov ax, 0x3d00
    int 0x21
    jnc .opened
    note " there is none"
    ret
.opened:
    mov bx, ax
    mov dx, contents
    mov cx, CONTENTS_SIZE - 1
    mov ah, 0x3f
    int 0x21
    mov di, contents
    add di, ax
    mov byte [di], 0
    mov ah, 0x3e
    int 0x21
    push ds
    pop es
    cld
    mov si, contents
.line:                          ; SI: its beginning
    mov bx, si
.end:
    lodsb
    test al, al
    jz .done
    cmp al, 13
    jne .end
    mov byte [si - 1], 0
    inc si                      ; behind the line feed
    cmp byte [bx], 0
    je .line
    mov di, wanted
.text:                          ; DI: one of the texts
    cmp byte [di], 0
    je .line
    mov cx, 0
.length:
    inc cx
    push bx
    mov bx, cx
    cmp byte [di + bx], 0
    pop bx
    jne .length
    mov dx, bx                  ; where it could be in the line
.place:
    push si
    push di
    push cx
    mov si, dx
    xchg si, di
    repe cmpsb
    pop cx
    pop di
    pop si
    je .found
    inc dx
    push bx
    mov bx, dx
    cmp byte [bx], 0
    pop bx
    jne .place
    add di, cx
    inc di
    jmp .text
.found:
    logs "", ds, bx
    jmp .line
.done:
    ret
SEGMENT_AGAIN 2
watson_log: db 'C:\WINDOWS\DRWATSON.LOG', 0
wanted:
    db ' fault at ', 0
    db 'Windows version', 0
    db 'Retail', 0
    db 'Page Size', 0
    db 'tasks executing', 0
    db 'Math coprocessor', 0
    db '80486', 0
    db ' mode', 0
    db 'FileName', 0
    db 0
CONTENTS_SIZE equ 0x1000
contents: times CONTENTS_SIZE db 0
MODULE_END
