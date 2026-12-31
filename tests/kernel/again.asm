; SPDX-License-Identifier: GPL-2.0-or-later
; Windows ends and starts again, as KERNEL is told by USER for ExitWindows: at once, and
; after what a setup program made with Microsoft's toolkit has left to do in _MSSETUP.BAT.
; What is right was measured with that toolkit's own program (docs/KERNEL.md, "Windows starts
; again"); this one only has its name.
%define MODULE 'AGAIN'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "steps.inc"

%macro MAKE 1-4 0, text, 4      ; file, attributes, what is in it
    TEXT %1
    mov dx, last_text
    mov cx, %2
    mov si, %3
    mov di, %4
    call make
%endmacro
%macro FOLDER 1
    TEXT %1
    mov dx, last_text
    mov ah, 0x39
    int 0x21
%endmacro
%macro THERE 1
    TEXT %1
    mov dx, last_text
    mov ax, 0x4300
    int 0x21
    sbb ax, ax
    inc ax
    log %1, ax
%endmacro
make:
    mov ah, 0x3c
    int 0x21
    mov bx, ax
    mov cx, di
    mov dx, si
    mov ah, 0x40
    int 0x21
    mov ah, 0x3e
    int 0x21
    ret

start:
    kernel InitTask
    kernel WaitEvent, 0
    WHICH_START
    log 'start', ax
    cmp ax, 1
    ja .second
    kernel ExitKernel, 0x42
.second:
    cmp ax, 2
    ja .third
    MAKE 'C:\GONE.TXT'
    MAKE 'C:\READONLY.TXT', 1
    MAKE 'C:\OLD.TXT'
    MAKE 'C:\FROM.TXT'
    MAKE 'C:\REPLACED.TXT', 1, other, 5
    MAKE 'C:\STAYS.TXT'
    FOLDER 'C:\EMPTY'
    FOLDER 'C:\FULL'
    MAKE 'C:\FULL\X.TXT'
    TEXT 'C:\FULL'              ; a mark, which stops nobody from writing into it
    mov dx, last_text
    mov ax, 0x4301
    mov cx, 1
    int 0x21
    MAKE 'C:\FULL\Y.TXT'
    TEXT 'C:\FULL'
    mov dx, last_text
    mov ax, 0x4300
    int 0x21
    log 'attributes of a folder', cx
    MAKE 'C:\WINDOWS\_MSRSTRT.EXE'
    MAKE 'C:\WINDOWS\_MSSETUP.BAT', 0, batch, batch_end - batch
    mov ax, 0x4b20              ; where USER writes the name of the program
    int 0x2f
    log 'INT 2Fh 4B20h', ax
    mov bx, dx
    mov di, cx
    mov ax, 0x0002
    int 0x31
    mov es, ax
    mov si, program
    mov cx, program_end - program
    cld
    rep movsb
    kernel ExitKernel, 0x44
.third:
    THERE 'C:\GONE.TXT'
    THERE 'C:\READONLY.TXT'
    THERE 'C:\OLD.TXT'
    THERE 'C:\NEW.TXT'
    THERE 'C:\FROM.TXT'
    TEXT 'C:\REPLACED.TXT'
    mov dx, last_text
    mov ax, 0x3d00
    int 0x21
    mov bx, ax
    mov cx, 10
    mov dx, buffer
    mov ah, 0x3f
    int 0x21
    log 'length of C:\REPLACED.TXT', ax
    mov ah, 0x3e
    int 0x21
    THERE 'C:\EMPTY'
    THERE 'C:\FULL'
    THERE 'C:\FULL\Y.TXT'
    THERE 'C:\STAYS.TXT'
    THERE 'C:\WINDOWS\_MSSETUP.BAT'
    THERE 'C:\WINDOWS\_MSRSTRT.EXE'
    LAST_START
    note 'end'
    mov ax, 0x4c00
    int 0x21
SEGMENT_AGAIN 2
program: db 'C:\WINDOWS\_MSRSTRT.EXE', 0
program_end:
text: db 'text'
other: db 'other'
batch: db 'DEL C:\gone.txt', 13, 10, 'DEL C:\readonly.txt', 13, 10, 'DEL C:\missing.txt', 13, 10
    db 'REN C:\old.txt new.txt', 13, 10, 'REN C:\from.txt replaced.txt', 13, 10
    db 'RMDIR C:\empty', 13, 10, 'rmdir C:\full', 13, 10
    db 'COPY C:\new.txt C:\copy.txt', 13, 10, 'DEL C:\stays.txt', 13, 10 ; it ends at a command that it does not know
batch_end:
buffer: times 10 db 0
MODULE_END
