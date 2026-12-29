// SPDX-License-Identifier: GPL-2.0-or-later
// Adapted for neo3x (2026-12-29) from Neo98's tools/direct_bridge.S: the guest
// leaves only through signals, a pending break is seen before entering, and
// the entry uses a stack that gives the guest a clean high word of ESP.
//
// The way into 16-bit code and out again. docs/CPU.md explains the design.
#include "bridge.h"
.text
.p2align 4
.global neo3x_enter
.type neo3x_enter,@function
neo3x_enter:
    movq %rsp,FRAME_HOST_SP(%rdi)
    movq %rbx,FRAME_HOST_RBX(%rdi)
    movq %rbp,FRAME_HOST_RBP(%rdi)
    movq %r12,FRAME_HOST_R12(%rdi)
    movq %r13,FRAME_HOST_R13(%rdi)
    movq %r14,FRAME_HOST_R14(%rdi)
    movq %r15,FRAME_HOST_R15(%rdi)
    rdfsbase %rax
    movq %rax,FRAME_HOST_FSBASE(%rdi)
    rdgsbase %rax
    movq %rax,FRAME_HOST_GSBASE(%rdi)
    movw %ds,FRAME_HOST_DS(%rdi)
    movw %es,FRAME_HOST_ES(%rdi)
    movw %fs,FRAME_HOST_FS(%rdi)
    movw %gs,FRAME_HOST_GS(%rdi)
    movw %ss,FRAME_HOST_SS(%rdi)
    pushfq
    popq FRAME_HOST_FLAGS(%rdi)
    fxsave64 FRAME_HOST_FP(%rdi)
    movq %rdi,%r12
    movq %rdi,neo3x_active_frame(%rip)
    // From here to the IRETQ a break signal sends the thread to neo3x_leave;
    // one that came earlier has set the flag.
    cmpl $0,neo3x_break_pending(%rip)
    jne .Lbreak_before_entry
    // IRETQ to a 16-bit stack loads SP alone: the high word of ESP stays that
    // of this stack, and bits 16-31 of its address are zero.
    movq FRAME_ENTRY_STACK(%r12),%rsp
    pushq FRAME_SS(%r12)
    pushq 32(%r12)
    pushq FRAME_FLAGS(%r12)
    pushq FRAME_CS(%r12)
    pushq FRAME_IP(%r12)
    movw FRAME_ES(%r12),%ax
    movw %ax,%es
    movw FRAME_DS(%r12),%ax
    movw %ax,%ds
    movw FRAME_FS(%r12),%ax
    movw %ax,%fs
    movw FRAME_GS(%r12),%ax
    movw %ax,%gs
    fxrstor64 FRAME_GUEST_FP(%r12)
    movl 0(%r12),%eax
    movl 8(%r12),%ecx
    movl 16(%r12),%edx
    movl 24(%r12),%ebx
    movl 40(%r12),%ebp
    movl 48(%r12),%esi
    movl 56(%r12),%edi
    iretq
.global neo3x_enter_end
neo3x_enter_end:
.Lbreak_before_entry:
    movq $EVENT_BREAK,FRAME_EVENT(%r12)
    // fall through

// R12 holds the frame. Restores what a C++ caller expects and returns to the
// caller of neo3x_enter.
.global neo3x_leave
.type neo3x_leave,@function
neo3x_leave:
    movq FRAME_HOST_SP(%r12),%rsp
    call .Lhost_segments
    movq FRAME_HOST_RBX(%r12),%rbx
    movq FRAME_HOST_RBP(%r12),%rbp
    movq FRAME_HOST_R13(%r12),%r13
    movq FRAME_HOST_R14(%r12),%r14
    movq FRAME_HOST_R15(%r12),%r15
    movq FRAME_HOST_R12(%r12),%r12
    movq $0,neo3x_active_frame(%rip)
    ret
.size neo3x_leave,.-neo3x_leave
.size neo3x_enter,.-neo3x_enter

// The host's flags, segment registers, FS and GS bases (thread-local storage)
// and floating-point state, from the frame in R12. Changes RAX.
.Lhost_segments:
    pushq FRAME_HOST_FLAGS(%r12)
    popfq
    movw FRAME_HOST_DS(%r12),%ax
    movw %ax,%ds
    movw FRAME_HOST_ES(%r12),%ax
    movw %ax,%es
    movw FRAME_HOST_FS(%r12),%ax
    movw %ax,%fs
    movw FRAME_HOST_GS(%r12),%ax
    movw %ax,%gs
    movw FRAME_HOST_SS(%r12),%ax
    movw %ax,%ss
    movq FRAME_HOST_FSBASE(%r12),%rax
    wrfsbase %rax
    movq FRAME_HOST_GSBASE(%r12),%rax
    wrgsbase %rax
    fxrstor64 FRAME_HOST_FP(%r12)
    ret

// Linux starts a signal handler in 64-bit code, but with the guest's DS, ES,
// FS and GS, and so without the host's thread-local storage. Keep the guest's
// selectors, restore the host's, then go to C++. When the signal belongs to
// the host itself, put everything back before returning to it.
.p2align 4
.global neo3x_signal
.type neo3x_signal,@function
neo3x_signal:
    pushq %r12
    subq $32,%rsp
    rdfsbase %rax
    movq %rax,0(%rsp)
    rdgsbase %rax
    movq %rax,8(%rsp)
    movw %ds,16(%rsp)
    movw %es,18(%rsp)
    movw %fs,20(%rsp)
    movw %gs,22(%rsp)
    xorl %ecx,%ecx
    movq neo3x_active_frame(%rip),%r12
    testq %r12,%r12
    jz .Lcall_handler
    movl $186,%eax // gettid
    syscall
    xorl %ecx,%ecx
    cmpq neo3x_guest_thread(%rip),%rax
    jne .Lcall_handler
    cmpw $0x33,184(%rdx) // uc_mcontext.gregs[REG_CSGSFS], checked in native_cpu.cpp
    je .Lhost_interrupted
    movzwl 16(%rsp),%eax
    movq %rax,FRAME_DS(%r12)
    movzwl 18(%rsp),%eax
    movq %rax,FRAME_ES(%r12)
    movzwl 20(%rsp),%eax
    movq %rax,FRAME_FS(%r12)
    movzwl 22(%rsp),%eax
    movq %rax,FRAME_GS(%r12)
.Lhost_interrupted:
    call .Lhost_segments
    movq %r12,%rcx
.Lcall_handler:
    cld
    call neo3x_handle_signal
    testl %eax,%eax
    jnz .Lsignal_done
    movw 16(%rsp),%ax
    movw %ax,%ds
    movw 18(%rsp),%ax
    movw %ax,%es
    movw 20(%rsp),%ax
    movw %ax,%fs
    movw 22(%rsp),%ax
    movw %ax,%gs
    movq 0(%rsp),%rax
    wrfsbase %rax
    movq 8(%rsp),%rax
    wrgsbase %rax
.Lsignal_done:
    addq $32,%rsp
    popq %r12
    ret
.size neo3x_signal,.-neo3x_signal

.bss
.p2align 3
.global neo3x_active_frame
neo3x_active_frame:
    .quad 0
.global neo3x_guest_thread
neo3x_guest_thread:
    .quad 0
.global neo3x_break_pending
neo3x_break_pending:
    .long 0
.section .note.GNU-stack,"",@progbits
