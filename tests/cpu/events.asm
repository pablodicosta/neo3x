; SPDX-License-Identifier: GPL-2.0-or-later
; Faults, interrupts and flags. Each entry point is one case; the table of
; their offsets stands at the start of the data segment, in the order of the
; Case enumeration in test_cpu.cpp.
%include "fixture.inc"
section head
    dw 2
    dw section.main.start, main_size, CODE
    dw section.vars.start, vars_size, DATA

section main vstart=0
past_limit:                     ; #GP: a read past the end of a segment
    mov si, 0x1234
at_past_limit:
    mov ax, [vars_size]
write_code:                     ; #GP: a write to a code segment
    mov byte [cs:0], 1
bad_selector:                   ; #GP with the selector
    mov ax, 0x0fff
at_bad_selector:
    mov es, ax
bios_data:                      ; 0040h, the BIOS data on a real PC
    mov ax, 0x40
at_bios_data:
    mov es, ax
divide:                         ; #DE
    xor cx, cx
at_divide:
    div cx
invalid:                        ; #UD
    ud2
stack_limit:                    ; #SS: below the stack segment's size
    mov bp, 0xfff0
at_stack_limit:
    mov ax, [bp]
interrupts:                     ; INT with registers in and out
    mov ax, 0x3000
    int 0x21
    jnc .no_carry
    mov [int_carry], ax
.no_carry:
    int3
    mov ax, 0x7fff
    add ax, 1
    into
    int 0x80                    ; must not reach Linux: this would be exit(7)
    EXIT
linux_call:
    mov eax, 1
    mov ebx, 7
    int 0x80
    EXIT
flags:                          ; CLI and STI
    cli
    int 0x60
    sti
    int 0x61
    EXIT
alignment:                      ; the test for a 486: AC, then a stack access
    pushfd
    pop eax
    or eax, 0x40000
    push eax
    popfd
    mov eax, [misaligned]
    mov [aligned_result], ax
    EXIT
port:                           ; #GP: no port access
    in al, 0x61
spin:                           ; until the host sets the flag
    mov cx, 0xbeef
    mov edx, 0x12345678
.wait:
    cmp word [release], 0
    je .wait
    mov [spin_cx], cx
    mov [spin_edx], edx
    EXIT
floating:                       ; the x87 state survives calls to C++
    fld1
    fldpi
    int 0x60
    fmulp st1, st0
    fistp word [pi_rounded]
    EXIT
steps:                          ; many interrupts in a row, for the races
    mov ecx, 0
.next:
    int 0x60
    inc ecx
    cmp ecx, [step_count]
    jne .next
    mov [steps_done], ecx
    EXIT
main_size equ $ - $$

section vars vstart=0
    dw past_limit, write_code, bad_selector, divide, invalid, stack_limit, interrupts, linux_call
    dw flags, alignment, port, spin, floating, steps, bios_data
    dw at_past_limit, at_bad_selector, at_divide, at_stack_limit, at_bios_data
int_carry:      dw 0
aligned_result: dw 0
release:        dw 0
spin_cx:        dw 0
spin_edx:       dd 0
pi_rounded:     dw 0
step_count:     dd 0
steps_done:     dd 0
                db 0
misaligned:     dd 0x5678
vars_size equ $ - $$
