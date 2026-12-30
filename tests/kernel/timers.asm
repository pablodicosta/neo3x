; SPDX-License-Identifier: GPL-2.0-or-later
; SYSTEM's timers: functions that are called at interrupt time, also while the
; program calls nothing. They write down what they find; the program logs it.
%define MODULE 'TIMERS'
%include "ne.inc"
%include "kernel.inc"
%include "drivers.inc"
MODULE_REFERENCE SYSTEM, 'SYSTEM'
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

TICKS equ 0x6c                  ; the PC's count of timer interrupts, in the BIOS data

%macro CREATE 2                 ; rate in ms, procedure
    system CreateSystemTimer, word %1, word [code], word %2
    mov [timer], ax
%endmacro
%macro KILL 0
    system KillSystemTimer, word [timer]
%endmacro
; Until the word is not less, without calling anything
%macro SPIN_UNTIL 2
    %%again:
    cmp word [%1], %2
    jb %%again
%endmacro
; Ticks from the timer's creation to its first call, and from that to the second
%macro RATE 1
    call at_a_tick
    mov [created], ax
    mov word [count], 0
    CREATE %1, remember_ticks
    SPIN_UNTIL count, 2
    KILL
    mov ax, [ticks]
    sub ax, [created]
    log %strcat('rate ', %str(%1), ': first call after ticks'), ax
    mov ax, [ticks + 2]
    sub ax, [ticks]
    log " second", ax
%endmacro
; A procedure begins with its own data segment in DS.
%macro PROCEDURE 0
    push ds
    push ax
    MOV_SEGMENT ax, 2
    mov ds, ax
    pop ax
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    MOV_SEGMENT ax, 1
    mov [code], ax
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    mov [bios], ax
    kernel GetCurrentTask
    mov [task], ax
    system EnableSystemTimers   ; USER has done it, if there is one

    system InquireSystem, 0, 0
    logd "microseconds of a tick", dx, ax
    system InquireSystem, 1, 2
    log "drive C:", ax
    system InquireSystem, 1, 25
    log "drive Z:", ax

    ; Programs also use the selector 0040h for the BIOS data, without asking.
    call at_a_tick
    mov cx, ax
    mov ax, 0x40
    mov es, ax
    sub cx, [es:TICKS]
    log "MOV ES,AX with 0040h: another count", cx
    call at_a_tick
    mov cx, ax
    mov si, forty
    mov es, [si + 2]
    sub cx, [es:TICKS]
    log "MOV ES,[SI+2]", cx
    call at_a_tick
    mov cx, ax
    push word 0x40
    pop es
    sub cx, [es:TICKS]
    log "POP ES", cx
    call at_a_tick
    mov cx, ax
    mov ax, [bios]
    mov es, ax
    les bx, [forty]
    sub cx, [es:bx]
    log "LES BX,[pointer]", cx
    call at_a_tick
    mov cx, ax
    push bp
    push dword [forty]
    mov bp, sp
    les di, [bp]
    sub cx, [es:di]
    log "LES DI,[BP]", cx
    mov bx, bp
    call at_a_tick
    mov cx, ax
    push ds
    lds si, [ss:bx]
    sub cx, [si]
    mov dx, ds
    pop ds
    log "LDS SI,[SS:BX]", cx
    push ds
    push dx
    pop ds                      ; the selector that LDS left, once more
    mov cx, [si]
    pop ds
    mov es, [bios]
    sub cx, [es:TICKS]
    log "PUSH DS, POP DS", cx
    add sp, 4
    pop bp

    ; What a procedure finds
    mov ax, sp
    mov [stack], ax
    CREATE 0, look
    log "created", word [count]
    SPIN_UNTIL count, 1
    KILL
    log "KillSystemTimer", ax
    mov ax, [seen_ax]
    sub ax, [timer]
    log "AX less the handle", ax
    mov ax, [seen_flags]
    and ax, 0x600
    log "interrupt and direction flag", ax
    KILL
    sub ax, [timer]
    log "KillSystemTimer again, less the handle", ax
    system KillSystemTimer, 0
    log "KillSystemTimer(0)", ax

    ; Registers of the program that is interrupted, and its flags
    mov word [count], 0
    CREATE 0, spoil
    mov ax, 0x1111
    mov bx, 0x2222
    mov cx, 0x3333
    mov dx, 0x4444
    mov si, 0x5555
    mov di, 0x6666
    mov bp, 0x7777
    std
.interrupted:
    cmp byte [count], 3
    jb .interrupted
    pushf
    cld
    log "after interrupts: AX", ax
    log " BX", bx
    log " CX", cx
    log " DX", dx
    log " SI", si
    log " DI", di
    log " BP", bp
    pop ax
    and ax, 0x400
    log " direction flag", ax
    mov ax, sp
    sub ax, [stack]
    log " SP moved", ax
    KILL

    ; How often
    RATE 0
    RATE 54
    RATE 55
    RATE 109
    RATE 110
    RATE 164
    RATE 165
    RATE 300

    ; Handles, until there are no more
    mov word [previous], 0
    xor si, si
.more:
    system CreateSystemTimer, word 1000, word [code], word nothing
    mov [timers + si], ax
    add si, 2
    test ax, ax
    jz .full
    cmp word [previous], 0
    je .first
    mov bx, ax
    sub bx, [previous]
    cmp bx, 8
    je .first
    log "another distance", bx
.first:
    mov [previous], ax
    cmp si, 40
    jb .more
.full:
    log "the last CreateSystemTimer", ax
    cmp si, 4
    setb al
    mov ah, 0
    log "none was free", ax
    cmp si, 9 * 2               ; the places of those that were made, and of the 0
    setbe al
    mov ah, 0
    log "eight at most", ax
.free:
    sub si, 2
    js .freed
    mov ax, [timers + si]
    test ax, ax
    jz .free
    system KillSystemTimer, ax
    test ax, ax
    jz .free
    log "not freed", ax
    jmp .free
.freed:

    ; Nothing is called while interrupts are off; it is made up for once.
    call at_a_tick
    mov word [count], 0
    CREATE 0, just_count
    cli
    mov word [count], 0
    mov es, [bios]
    mov ax, [es:TICKS]
    mov ecx, 600000000
.held:
    dec ecx
    jnz .held
    sub ax, [es:TICKS]
    mov dx, [count]             ; before DOS turns interrupts on
    sti
    log "ticks while interrupts are off", ax
    log "calls", dx
    SPIN_UNTIL count, 1
    note "called after STI"
    KILL

    ; A procedure that takes longer than a tick
    mov word [count], 0
    mov word [nested], 0
    CREATE 0, slow
    SPIN_UNTIL count, 2
    KILL
    log "calls in one that takes long", word [nested]

    ; One that ends its own timer
    mov word [count], 0
    CREATE 0, kill_itself
    call at_a_tick
    call at_a_tick
    call at_a_tick
    log "calls of one that kills itself", word [count]

    ; The count of milliseconds
    call at_a_tick
    system GetSystemMsecCount
    mov [milliseconds], ax
    mov [milliseconds + 2], dx
    mov cx, 10
.ten:
    call at_a_tick
    loop .ten
    system GetSystemMsecCount
    sub ax, [milliseconds]
    sbb dx, [milliseconds + 2]
    sub ax, 549
    cmp ax, 1
    setbe al
    mov ah, 0
    log "549 or 550 ms in ten ticks", ax
    log " high word", dx

    ; Off and on
    mov word [count], 0
    CREATE 0, just_count
    system DisableSystemTimers
    mov word [count], 0
    system GetSystemMsecCount
    mov [milliseconds], ax
    call at_a_tick
    call at_a_tick
    call at_a_tick
    log "calls while disabled", word [count]
    system GetSystemMsecCount
    sub ax, [milliseconds]
    log "milliseconds while disabled", ax
    system DisableSystemTimers
    system EnableSystemTimers
    SPIN_UNTIL count, 1
    note "called again after one EnableSystemTimers"
    system EnableSystemTimers
    KILL

    ; A task that waits is woken.
    mov word [count], 0
    mov ax, [task]
    mov [wake], ax
    CREATE 110, post
    kernel WaitEvent, 0
    log "WaitEvent", ax
    log "calls", word [count]
    kernel WaitEvent, 0
    log "WaitEvent", ax
    log "calls", word [count]
    KILL
    note "end"
    mov ax, 0x4c00
    int 0x21

at_a_tick:                      ; waits for the next one; AX: the count; sets ES
    mov es, [bios]
    mov ax, [es:TICKS]
.wait:
    cmp ax, [es:TICKS]
    je .wait
    mov ax, [es:TICKS]
    ret

look:
    PROCEDURE
    mov [seen_ax], ax
    pushf
    pop word [seen_flags]
    inc word [count]
    pop ds
nothing:
    retf

spoil:
    PROCEDURE
    inc word [count]
    pop ds
    xor ax, ax
    xor bx, bx
    xor cx, cx
    xor dx, dx
    mov es, ax
    cld
    retf

remember_ticks:
    PROCEDURE
    push es
    push bx
    mov es, [bios]
    mov ax, [es:TICKS]
    mov bx, [count]
    cmp bx, 2
    jae .enough
    add bx, bx
    mov [ticks + bx], ax
.enough:
    inc word [count]
    pop bx
    pop es
    pop ds
    retf

just_count:
    PROCEDURE
    inc word [count]
    pop ds
    retf

slow:
    PROCEDURE
    cmp word [inside], 0
    je .alone
    inc word [nested]
.alone:
    inc word [inside]
    push es
    mov es, [bios]
    call at_a_tick
    call at_a_tick
    pop es
    dec word [inside]
    inc word [count]
    pop ds
    retf

kill_itself:
    PROCEDURE
    inc word [count]
    system KillSystemTimer, word [timer]
    pop ds
    retf

post:
    PROCEDURE
    inc word [count]
    kernel PostEvent, word [wake]
    pop ds
    retf

SEGMENT_AGAIN 2
forty: dw TICKS, 0x40
code: dw 0
bios: dw 0
task: dw 0
wake: dw 0
stack: dw 0
timer: dw 0
count: dw 0
created: dw 0
ticks: dw 0, 0
seen_ax: dw 0
seen_flags: dw 0
previous: dw 0
inside: dw 0
nested: dw 0
milliseconds: dw 0, 0
timers: times 24 dw 0
MODULE_END
