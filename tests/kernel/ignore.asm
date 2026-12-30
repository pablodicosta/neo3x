; SPDX-License-Identifier: GPL-2.0-or-later
; A program faults, and the user chooses Ignore in the box: what the instruction
; has done then. With user.asm in place of USER.
%define MODULE 'IGNORE'
%include "ne.inc"
%include "kernel.inc"
MODULE_REFERENCE USER, 'USER'
SET_BUTTON equ 336
IGNORE_IT equ 3
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

BAD_SELECTOR equ 0xfff7
OUTSIDE equ 0xfff0              ; beyond the end of the segment

; Each instruction has a task of its own, because some end it: a letter in its
; command line says which one.
%assign cases 0
%macro IGNORED 1+
%assign cases cases + 1
    cmp byte [letter], '@' + cases
    jne %%next
    %defstr %%text %1
    note %%text
    call known_registers
    %1
    call log_changes
    jmp done
%%next:
%endmacro

start:
    mov al, [es:0x81]
    mov [letter], al
    kernel InitTask
    kernel WaitEvent, 0
    cmp byte [letter], 'A'
    jae one_case
    push word IGNORE_IT
    CALL_IMPORT USER, SET_BUTTON
.next:
    inc byte [command + 11]
    mov ax, command
    kernel WinExec, ds, ax, 1
    kernel Yield
    kernel Yield
    kernel Yield
    cmp byte [command + 11], '@' + CASES
    jb .next
    note "end"
done:
    mov ax, 0x4c00
    int 0x21

one_case:
    xor ax, ax
    mov es, ax                  ; and it stays 0
    IGNORED mov [OUTSIDE], ax
    IGNORED mov ax, [OUTSIDE]
    IGNORED mov al, [OUTSIDE]
    IGNORED mov ax, [es:bx]
    IGNORED mov [es:bx+0x1234], dl
    IGNORED mov byte [es:bx+si+5], 7
    IGNORED mov word [es:di], 0x1234
    IGNORED add ax, [es:bx]
    IGNORED add word [es:bx], 0x1234
    IGNORED add word [es:bx], 5
    IGNORED cmp byte [es:bx], 5
    IGNORED test word [es:bx], 0x1234
    IGNORED not word [es:bx]
    IGNORED inc word [es:bx]
    IGNORED shl word [es:bx], 3
    IGNORED imul cx, [es:bx], 3
    IGNORED movzx ecx, byte [es:bx]
    IGNORED mov ecx, [es:bx]
    IGNORED mov dword [es:bx], 0x12345678
    IGNORED mov ax, [es:ebx+ecx*2+0x10]
    IGNORED les bx, [OUTSIDE]
    IGNORED lds bx, [es:bx]
    IGNORED mov es, [bad]
    IGNORED les bx, [bad_pointer]
    IGNORED push word [es:bx]
    IGNORED pop word [es:bx]
    IGNORED lodsw
    IGNORED es lodsb
    IGNORED stosw
    IGNORED movsb
    IGNORED rep movsw
    IGNORED rep stosb
    IGNORED repne scasb
    IGNORED cmpsb
    IGNORED xlatb
    IGNORED call far [bad_pointer]
    IGNORED call far [es:bx]
    IGNORED call [es:bx]
    IGNORED jmp [es:bx]
    IGNORED jmp far [es:bx]
    IGNORED fld qword [es:bx]
    IGNORED fnstcw [es:bx]
    IGNORED div word [es:bx]
    IGNORED xchg [es:bx], ax
    IGNORED mov [es:bx], ss
    IGNORED lfs bx, [es:bx]
    IGNORED bt [es:bx], ax
    IGNORED setz [es:bx]
    IGNORED imul cx, [es:bx]
    IGNORED bound bx, [es:bx]
    IGNORED lock inc word [es:bx]
    IGNORED rol byte [es:bx], 1
    IGNORED rol word [es:bx], cl
    IGNORED retf                ; to what known_registers pushed, and a word more
    IGNORED pop es              ; what known_registers pushed
    IGNORED pop fs
CASES equ cases

known_registers:
    pop word [return]
    mov [stack], sp             ; below it, one word
    mov ax, 0x1111
    mov bx, 0x2222
    mov ecx, 0x3333
    mov dx, 0x4444
    mov si, OUTSIDE
    mov di, 0x6666
    push word BAD_SELECTOR
    jmp [return]

%macro CHANGED 3                ; name, register, what it was
    cmp word [%2], %3
    je %%same
    log %1, word [%2]
%%same:
%endmacro
log_changes:
    push ds                     ; LDS may have changed it
    push ss                     ; the program's own data segment
    pop ds
    pop word [ds_]
    pop word [return]
    mov [stack_now], sp
    mov sp, [stack]
    mov [ax_], ax
    mov [bx_], bx
    mov [cx_], cx
    mov [dx_], dx
    mov [si_], si
    mov [di_], di
    mov [es_], es
    mov ax, ds
    sub [ds_], ax
    CHANGED " AX", ax_, 0x1111
    CHANGED " BX", bx_, 0x2222
    CHANGED " CX", cx_, 0x3333
    CHANGED " DX", dx_, 0x4444
    CHANGED " SI", si_, OUTSIDE
    CHANGED " DI", di_, 0x6666
    CHANGED " ES", es_, 0
    cmp word [ds_], 0
    je .same_ds
    add [ds_], ax
    log " DS", word [ds_]
.same_ds:
    mov ax, [stack]
    sub ax, [stack_now]
    cmp ax, 2
    je .same_stack
    log " bytes on the stack in place of 2", ax
    mov bx, [stack_now]
    log " the last one", word [ss:bx]
.same_stack:
    xor ax, ax
    mov es, ax
    jmp [return]

SEGMENT_AGAIN 2
command: db 'IGNORE.EXE @', 0
letter: db 0
return: dw 0
stack: dw 0
stack_now: dw 0
bad: dw BAD_SELECTOR
bad_pointer: dw 0x5555, BAD_SELECTOR
ax_: dw 0
bx_: dw 0
cx_: dw 0
dx_: dw 0
si_: dw 0
di_: dw 0
es_: dw 0
ds_: dw 0
MODULE_END
