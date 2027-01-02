; SPDX-License-Identifier: GPL-2.0-or-later
; What programs can ask to find out in which mode Windows runs (INT 2Fh), and the functions that
; virtual device drivers have for programs in 386 Enhanced mode. Not here: 1688h and 168Ah, for
; the table of all selectors, which neo3x does not give away.
%define MODULE 'WHATMODE'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro ASK 2-3 0x1111           ; title, AX, BX
    mov ax, %2
    mov bx, %3
    mov cx, 0x2222
    mov dx, 0x3333
    stc
    int 0x2f
    pushf
    note %1
    log '    AX', ax
    log '    BX', bx
    log '    CX', cx
    log '    DX', dx
    popf
    sbb ax, ax
    log '    carry', ax
%endmacro
%macro DRIVER 1                 ; its number: [entry] for its functions; ZF if it has none
    mov ax, 0x1684
    mov bx, %1
    xor di, di
    mov es, di
    int 0x2f
    mov [entry], di
    mov [entry + 2], es
    mov cx, es
    or cx, di
%endmacro
%macro CALL_DRIVER 2            ; title, function: in both registers from which drivers take it
    mov eax, %2
    mov edx, eax
    mov ebx, 0x11112222
    mov ecx, 0x33334444
    push ds                     ; the shell's does not keep them
    push es
    call far [entry]
    pop es
    pop ds
    pushf
    note %1
    push eax
    pop word [low_word]
    pop word [high_word]
    logd '    EAX', word [high_word], word [low_word]
    push ecx
    pop word [low_word]
    pop word [high_word]
    logd '    ECX', word [high_word], word [low_word]
    log '    BX', bx
    popf
    sbb ax, ax
    log '    carry', ax
%endmacro

%macro SWITCHING 2              ; what USER does for Alt+Tab, so that the windows of DOS programs wait
    mov ax, %2
    mov dx, 0x14
    push ds
    push es
    call far [entry]
    pop es
    pop ds
    pushf
    log %1, ax
    popf
    sbb ax, ax
    log '    carry', ax
%endmacro

SCREEN equ 0x0a
SHELL equ 0x17

start:
    kernel InitTask
    kernel WaitEvent, 0
    kernel GetWinFlags
    log 'GetWinFlags', ax
    note 'the virtual device drivers with functions for programs'
    xor bx, bx
.next:
    mov [device], bx
    DRIVER [device]
    jz .none
    log 'driver', word [device]
    log '  AX', ax
    cmp word [device], SCREEN
    je .none
    CALL_DRIVER '  function 0', 0
    CALL_DRIVER '  function 7FFFh', 0x7fff
.none:
    mov bx, [device]
    inc bx
    cmp bx, 0x0480
    jb .next

    note 'one that is not there, with an address before'
    push ds
    pop es
    mov di, 0x1234
    mov ax, 0x1684
    mov bx, 0x7777
    int 0x2f
    log '  AX', ax
    log '  DI', di
    mov ax, ds
    mov bx, es
    cmp ax, bx
    sete al
    mov ah, 0
    log '  ES as before', ax

    DRIVER 5
    jz near .no_clock
    note 'the clock'
    mov eax, 0x0101
    call far [entry]
    mov [time], eax
    mov eax, 0x0100
    call far [entry]
    mov ebx, 1193               ; in a millisecond
    div ebx
    sub eax, [time]
    add eax, 300                ; they do not go on at the same moment
    cmp eax, 600
    setbe al
    mov ah, 0
    log '  0100h counts what 0101h tells', ax
    mov eax, 0x0102
    call far [entry]
    sub eax, [time]
    cmp eax, 400
    setbe al
    mov ah, 0
    log '  0102h too', ax
.again:
    mov eax, 0x0101
    call far [entry]
    sub eax, [time]
    cmp eax, 500
    jb .again
    note '  and it goes on'
.no_clock:
    DRIVER 0x21
    jz near .no_file
    note 'the swap file'
    mov ax, 1
    mov si, path
    mov di, other_path
    call far [entry]
    log '  AX', ax
    push ds
    pop es
    mov di, path
    logs '  its path', es, di
.no_file:
    ASK '1600h, Enhanced mode', 0x1600
    ASK '160Ah, the version and the mode', 0x160a
    ASK '1610h', 0x1610
    ASK '1680h, the rest of the turn', 0x1680
    ASK '1681h, nobody else', 0x1681
    ASK '1682h, everybody again', 0x1682
    ASK '1683h, this machine', 0x1683
    ASK '1686h, protected mode', 0x1686
    ASK '1687h, the host', 0x1687
    ASK '1689h, nothing to do', 0x1689
    ASK '168Bh, show a machine', 0x168b, 1
    ASK '4300h, extended memory', 0x4300
    ASK '4680h, Standard mode', 0x4680
    DRIVER SHELL
    jz near .no_shell
    SWITCHING 'USER switches between programs', 1
    SWITCHING 'and has done it', 0
.no_shell:
    ; The last one, because after this the original fails when any driver is called.
    DRIVER SCREEN
    jz .no_screen
    CALL_DRIVER 'the driver for the screen, function 0', 0
.no_screen:
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
device: dw 0
entry: dd 0
time: dd 0
low_word: dw 0
high_word: dw 0
path: times 128 db 0
other_path: times 128 db 0
MODULE_END
