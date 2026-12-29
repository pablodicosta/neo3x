; SPDX-License-Identifier: GPL-2.0-or-later
; Code in two segments, a call to C++ through a stub and back, a callback.
%include "fixture.inc"
section head
    dw 4
    dw section.main.start, main_size, CODE
    dw section.other.start, other_size, CODE
    dw section.vars.start, vars_size, DATA
    dw section.stubs.start, stubs_size, CODE

section main vstart=0
    mov ax, SEG(2)
    mov ds, ax
    ; 16-bit code in another segment
    mov ax, 1000
    call SEG(1):add_far
    mov [far_result], ax
    ; Sum(3, 0x00020004, 5) through a stub; a caller's registers survive
    mov esi, 0x11112222
    mov edi, 0x33334444
    mov ebx, 0x55556666
    mov bp, sp
    push word 3
    push dword 0x00020004
    push word 5
    call SEG(3):stub_sum
    mov [sum_low], ax
    mov [sum_high], dx
    cmp bp, sp                  ; the callee removed the arguments
    jne failed
    cmp esi, 0x11112222
    jne failed
    cmp edi, 0x33334444
    jne failed
    cmp ebx, 0x55556666
    jne failed
    ; C++ calls back into 16-bit code while it serves a call
    push word SEG(1)
    push word twice_far
    push word 21
    call SEG(3):stub_callback
    mov [callback_result], ax
    ; the high word of ESP is zero on a 16-bit stack
    mov eax, esp
    shr eax, 16
    mov [esp_high], ax
    mov word [done], 1
failed:
    EXIT
main_size equ $ - $$

section other vstart=0
add_far:
    add ax, 234
    retf
twice_far:                      ; word pascal far Twice(word value)
    push bp
    mov bp, sp
    push word 0                 ; a stub called from inside a callback
    pop ax
    call SEG(3):stub_nothing
    mov ax, [bp + 6]
    add ax, ax
    xor esi, esi                ; the caller must not see this
    pop bp
    retf 2
other_size equ $ - $$

section vars vstart=0
far_result:      dw 0
sum_low:         dw 0
sum_high:        dw 0
callback_result: dw 0
esp_high:        dw 0xffff
done:            dw 0
vars_size equ $ - $$

section stubs vstart=0
stub_sum:      STUB FN_SUM
stub_callback: STUB FN_CALLBACK
stub_nothing:  STUB FN_NOTHING
stubs_size equ $ - $$
