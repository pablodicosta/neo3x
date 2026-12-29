// SPDX-License-Identifier: GPL-2.0-or-later
// Adapted for neo3x (2026-12-29) from Neo98's tools/direct_bridge.h: one guest
// per process, every exit through a signal, and an own stack for the entry.
//
// The frame that bridge.S and native_cpu.cpp share while the guest runs.
#pragma once
#define FRAME_IP 64
#define FRAME_FLAGS 72
#define FRAME_ES 80
#define FRAME_CS 88
#define FRAME_SS 96
#define FRAME_DS 104
#define FRAME_FS 112
#define FRAME_GS 120
#define FRAME_HOST_SP 128
#define FRAME_HOST_RBX 136
#define FRAME_HOST_RBP 144
#define FRAME_HOST_R12 152
#define FRAME_HOST_R13 160
#define FRAME_HOST_R14 168
#define FRAME_HOST_R15 176
#define FRAME_HOST_FSBASE 184
#define FRAME_HOST_GSBASE 192
#define FRAME_HOST_FLAGS 200
#define FRAME_HOST_DS 208
#define FRAME_HOST_ES 210
#define FRAME_HOST_FS 212
#define FRAME_HOST_GS 214
#define FRAME_HOST_SS 216
#define FRAME_ENTRY_STACK 224
#define FRAME_EVENT 232
#define FRAME_HOST_FP 240
#define FRAME_GUEST_FP 752
// Frame::event
#define EVENT_NONE 0
#define EVENT_SIGNAL 1        // the guest raised a signal
#define EVENT_BREAK 2         // Cpu::Break, before or while the guest ran
#define EVENT_ENTRY_FAULT 3   // the processor refused to enter the guest
#ifndef __ASSEMBLER__
#include <cstddef>
#include <cstdint>
#include <signal.h> // IWYU pragma: keep (siginfo_t)
#include <sys/user.h>

struct alignas(16) BridgeFrame
{
    uint64_t gpr[8] = {}; // eax ecx edx ebx esp ebp esi edi
    uint64_t ip = 0, flags = 0;
    uint64_t segments[6] = {}; // es cs ss ds fs gs
    uint64_t host_sp = 0, host_rbx = 0, host_rbp = 0, host_r12 = 0, host_r13 = 0, host_r14 = 0, host_r15 = 0;
    uint64_t host_fsbase = 0, host_gsbase = 0, host_flags = 0;
    uint16_t host_ds = 0, host_es = 0, host_fs = 0, host_gs = 0, host_ss = 0, unused[3] = {};
    uint64_t entry_stack = 0;
    uint64_t event = EVENT_NONE;
    user_fpregs_struct host_fp = {}, guest_fp = {};
    // Of EVENT_SIGNAL and EVENT_ENTRY_FAULT
    uint64_t signal = 0, trap = 0, error = 0, address = 0;
};
static_assert(offsetof(BridgeFrame, ip) == FRAME_IP);
static_assert(offsetof(BridgeFrame, segments) == FRAME_ES);
static_assert(offsetof(BridgeFrame, host_sp) == FRAME_HOST_SP);
static_assert(offsetof(BridgeFrame, host_fsbase) == FRAME_HOST_FSBASE);
static_assert(offsetof(BridgeFrame, host_ds) == FRAME_HOST_DS);
static_assert(offsetof(BridgeFrame, host_ss) == FRAME_HOST_SS);
static_assert(offsetof(BridgeFrame, entry_stack) == FRAME_ENTRY_STACK);
static_assert(offsetof(BridgeFrame, event) == FRAME_EVENT);
static_assert(offsetof(BridgeFrame, host_fp) == FRAME_HOST_FP);
static_assert(offsetof(BridgeFrame, guest_fp) == FRAME_GUEST_FP);

extern "C"
{
    // Runs the guest from the frame's registers until something stops it.
    void neo3x_enter(BridgeFrame *);
    extern const unsigned char neo3x_enter_end[];
    // Where the signal handler sends the thread to leave the guest.
    void neo3x_leave();
    // The handler installed for every signal the guest can raise.
    void neo3x_signal(int, siginfo_t *, void *);
    // Its part in C++. Returns 1 when it sent the thread to neo3x_leave.
    int neo3x_handle_signal(int, siginfo_t *, void *, BridgeFrame *);
    extern BridgeFrame *neo3x_active_frame; // set while the guest runs
    extern uint64_t neo3x_guest_thread;     // the thread it runs on
    extern volatile uint32_t neo3x_break_pending;
}
#endif
