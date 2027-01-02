; SPDX-License-Identifier: GPL-2.0-or-later
; A user at work, for test programs that run as the shell: starts the programs
; of Windows, types, clicks, asks for pictures (picture.inc) and logs the files
; that the programs saved. After its MODULE, such a test program only includes this
; and says what the user does, from START_CLOCK or START_SESSION to MODULE_END.
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
%include "drivers.inc"
MODULE_REFERENCE SYSTEM, 'SYSTEM'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
%include "ask.inc"
%include "picture.inc"
%include "drives.inc"

%ifdef QUICK                    ; for neo3x: the original needs longer to start programs and to draw
  %define TIME(tenths) (((tenths) + 2) / 3)
%else
  %define TIME(tenths) (tenths)
%endif
%macro PAUSE 1                  ; tenths of a second
    mov si, TIME(%1)
    call pause
%endmacro
; Starts a program and gives it time to draw.
%macro PROGRAM 1
    TEXT %1
    kernel WinExec, ds, last_text, 1
    cmp ax, 32
    jae %%started
    log %strcat(%1, ' does not start'), ax
%%started:
    PAUSE 15
%endmacro
%macro PRESS 1                  ; keys by their names: 'alt-f a'
    ASK %strcat('@press ', %1)
    AWAIT_ANSWERS next_message
    PAUSE 12
%endmacro
%macro TYPE 1                   ; a text
    ASK %strcat('@type ', %1)
    AWAIT_ANSWERS next_message
    PAUSE 12
%endmacro
; Moves the active window to a place where the original, whose screen has eight
; pixels in a byte, leaves it too: x has to be a multiple of 8 (docs/DRIVERS.md).
%macro MOVE_ACTIVE 2
    user GetActiveWindow
    user SetWindowPos, ax, 0, %1, %2, 0, 0, 5 ; only that
    PAUSE 8
%endmacro
; For programs that show a blinking caret: from now on it stays as it is.
%macro STILL_CARET 0
    user SetCaretBlinkTime, 60000
%endmacro
%macro START_SESSION 0
    START_CLOCK
    STILL_CARET
%endmacro
; Ends Windows with all programs that still run.
%macro END_SESSION 0
    note "end"
    user ExitWindows, dword 0, 0
    note "Windows did not end"
%endmacro
; Saves under a name: the menu File, Save As, and what follows
%macro SAVE_AS 1
    PRESS 'alt-f a'
    TYPE %1
    PRESS 'enter'
%endmacro
; The left button at a place of the screen, and the pointer moved with it. One
; wish for all: while it is down, some programs let no other run.
%macro CLICK 2
    user SetCursorPos, %1, %2
    ASK '@click'
    AWAIT_ANSWERS next_message
    PAUSE 8
%endmacro
%macro DOUBLE_CLICK 2
    user SetCursorPos, %1, %2
    ASK '@click'
    ASK '@click'
    AWAIT_ANSWERS next_message
    PAUSE 8
%endmacro
%macro DRAG 4                   ; from, to
    user SetCursorPos, %1, %2
    %assign right %3 - %1
    %assign down %4 - %2
    %defstr right_text right
    %defstr down_text down
    ASK %strcat('@drag ', right_text, ' ', down_text)
    AWAIT_ANSWERS next_message
    PAUSE 12
%endmacro
; The clock says this from now on, on a day in April 1992.
%macro SET_CLOCK 3
    mov ah, 0x2b
    mov cx, 1992
    mov dx, 4 << 8 | 6
    int 0x21
    mov ah, 0x2d
    mov cx, %1 << 8 | %2
    mov dx, %3 << 8 | 20        ; a bit more, because DOS counts in ticks of 55 ms
    int 0x21
%endmacro
; The same, and the second does not end until RELEASE_CLOCK: for programs that show
; the time or begin with it, because the original reads them from the disk more
; slowly. Within the second it goes on, since the disk's driver waits with it.
%macro HOLD_CLOCK 3
    mov word [held_time], %1 << 8 | %2
    mov word [held_time + 2], %3 << 8 | 20
    SET_CLOCK %1, %2, %3
    call hold_clock
%endmacro
%macro RELEASE_CLOCK 0
    system KillSystemTimer, [holder]
%endmacro
; For boxes that let no other program run while they are there. So this is asked
; before: a picture when the box is there, and then the keys that close it.
%macro LATER 2                  ; the picture, the keys
    ASK '@wait 12'
    ASK %strcat('@picture ', %1)
    ASK %strcat('@press ', %2)
%endmacro
; A program, what it looks like, and its end.
%macro VISIT 2
    PROGRAM %1
    TAKE_PICTURE %2
    PRESS 'alt-f4'
%endmacro
; A file: its size, a sum of all, and how it begins. If it holds bytes that
; its program never set: only its size and its first bytes, as many as are given.
%macro LOG_FILE 1-2 0           ; name, bytes
    note %1
    TEXT %1
    mov dx, last_text
    mov word [known_bytes], %2
    call log_a_file
%endmacro

pause:                          ; for SI tenths of a second
    push si
    call next_message
    pop si
    dec si
    jnz pause
    ret

hold_clock:
    kernel GetWinFlags
    and ax, 0x20                ; 386 Enhanced mode
    mov [time_by_dos], ax
    mov ah, 0x34                ; whether DOS is at work
    int 0x21
    mov [dos_at_work], bx
    mov [dos_at_work + 2], es
    mov ax, 0x40
    mov es, ax
    mov ax, [es:0x6c]
    mov [held_ticks], ax
    MOV_SEGMENT ax, 1
    system CreateSystemTimer, 50, ax, word set_back
    mov [holder], ax
    ret
set_back:                       ; the BIOS's ticks, which DOS asks for the time
SAME_SECOND equ 9               ; ticks
    push ax
    push es
    push ds
    MOV_SEGMENT ax, 2
    mov ds, ax
    cmp word [time_by_dos], 0
    jne .by_dos
    mov ax, 0x40
    mov es, ax
    mov ax, [held_ticks]
    add ax, SAME_SECOND
    cmp [es:0x6c], ax
    jb .same
    sub ax, SAME_SECOND
    mov [es:0x6c], ax
.same:
    pop ds
    pop es
    pop ax
    retf
.by_dos:                        ; in Enhanced mode they are only a copy
    push bx
    push cx
    push dx
    les bx, [dos_at_work]
    cmp byte [es:bx], 0
    jne .busy
    mov cx, [held_time]
    mov dx, [held_time + 2]
    mov ah, 0x2d
    int 0x21
.busy:
    pop dx
    pop cx
    pop bx
    jmp .same

FILE_LINES equ 16               ; as many are shown
FILE_LINE equ 32                ; of that many bytes
log_a_file:
    mov ax, 0x3d00
    int 0x21
    jc .missing
    mov bx, ax
    xor si, si                  ; the sum
    xor di, di                  ; the lines
    xor bp, bp                  ; the size
.next:
    mov ah, 0x3f
    mov cx, FILE_LINE
    mov dx, file_line
    int 0x21
    test ax, ax
    jz .end
    add bp, ax
    mov cx, ax
    push si
    mov si, dx
    pop dx
.byte:
    lodsb
    mov ah, 0
    rol dx, 1
    add dx, ax
    loop .byte
    mov si, dx
    inc di
    cmp di, FILE_LINES
    ja .next
    mov ax, bp                  ; what this line has
    dec ax
    and ax, FILE_LINE - 1
    inc ax
    cmp word [known_bytes], 0
    je .show
    mov dx, di                  ; and what is known of it
    dec dx
    imul dx, FILE_LINE
    neg dx
    add dx, [known_bytes]
    jle .next
    cmp ax, dx
    jbe .show
    mov ax, dx
.show:
    logm " ", ds, word file_line, ax
    jmp .next
.end:
    mov ah, 0x3e
    int 0x21
    log " size", bp
    cmp word [known_bytes], 0
    jne .shown
    log " sum", si
.shown:
    ret
.missing:
    log " cannot be opened", ax
    ret

SEGMENT_AGAIN 2
held_ticks: dw 0
held_time: dw 0, 0             ; CX and DX of INT 21h 2Dh
time_by_dos: dw 0
dos_at_work: dd 0
holder: dw 0
file_line: times FILE_LINE db 0
known_bytes: dw 0
SEGMENT_AGAIN 1

start:
    push di
    kernel InitTask
    kernel WaitEvent, 0
    pop ax                      ; the instance
    user InitApp, ax
