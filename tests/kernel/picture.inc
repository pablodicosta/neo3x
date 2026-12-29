; SPDX-License-Identifier: GPL-2.0-or-later
; Pictures of the screen, for programs that draw or start others that do.
; Needs windows.inc and ask.inc, and a timer without a window (START_CLOCK).

; Messages come from now on, ten each second, also when nothing else happens.
%macro START_CLOCK 0
    user SetTimer, 0, 0, 100, dword 0
%endmacro

; Asks for a picture. The other end presses Esc when it has it.
%macro TAKE_PICTURE 1           ; name
    user GetAsyncKeyState, 0x1b ; forgets that it was pressed before
    ASK %strcat('@picture ', %1)
    call wait_for_escape
%endmacro

wait_for_escape:
    call next_message
    user GetAsyncKeyState, 0x1b
    test ax, ax                 ; it is down, or was since the last question
    jz wait_for_escape
    ret

next_message:
    push bp
    mov bp, sp
    sub sp, 18
    mov ax, sp
    user GetMessage, ss, ax, 0, 0, 0
    leave
    ret
