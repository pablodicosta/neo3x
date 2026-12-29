; SPDX-License-Identifier: GPL-2.0-or-later
; Every way to reach a segment that is not present. The host makes it present
; and the instruction runs again. It takes them away again at Nothing().
%include "fixture.inc"
section head
    dw 5
    dw section.main.start, main_size, CODE
    dw section.other.start, other_size, CODE | ABSENT
    dw section.vars.start, vars_size, DATA
    dw section.far.start, far_size, DATA | ABSENT
    dw section.stubs.start, stubs_size, CODE

section main vstart=0
    mov ax, SEG(2)
    mov ds, ax
    ; a data segment, by MOV
    mov ax, SEG(3)
    mov es, ax
    mov ax, [es:value]
    mov [by_mov], ax
    ; code, by a far call
    call SEG(1):answer
    mov [by_call], ax
    ; both absent again while ES holds the selector and OTHER is the caller:
    ; the return from the stub goes to a code segment that is not present
    call SEG(1):call_stub
    mov [by_return], ax
    mov ax, [es:value]
    mov [es_after], ax
    ; by POP and by LES
    call SEG(4):stub_nothing
    push word SEG(3)
    pop es
    mov ax, [es:value]
    mov [by_pop], ax
    call SEG(4):stub_nothing
    les bx, [pointer]
    mov ax, [es:bx]
    mov [by_les], ax
    mov word [done], 1
    EXIT
main_size equ $ - $$

section other vstart=0
answer:
    mov ax, 0x4242
    retf
call_stub:
    call SEG(4):stub_nothing
    mov ax, 0x4343
    retf
other_size equ $ - $$

section vars vstart=0
by_mov:    dw 0
by_call:   dw 0
by_return: dw 0
es_after:  dw 0
by_pop:    dw 0
by_les:    dw 0
done:      dw 0
pointer:   dw value, SEG(3)
vars_size equ $ - $$

section far vstart=0
    dw 0, 0
value: dw 0x7777
far_size equ $ - $$

section stubs vstart=0
stub_nothing: STUB FN_NOTHING
stubs_size equ $ - $$
