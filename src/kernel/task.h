// SPDX-License-Identifier: GPL-2.0-or-later
// A running program. Its task database (TDB) and program segment prefix (PSP)
// are in guest memory, in one block, laid out as in KRNL386 (docs/KERNEL.md).
#pragma once
#include <array>
#include <cstdint>
#include <sys/user.h>
#include <ucontext.h>
#include <vector>
#include "cpu/native_cpu.h"

namespace neo3x
{

struct Module;

// Offsets in the task database
namespace tdb
{
constexpr unsigned Next = 0, StackPointer = 2, StackSegment = 4, Events = 6, Priority = 8, Self = 0x0c,
                   ControlWord = 0x14, ErrorMode = 0x18, ExpectedVersion = 0x1a, Instance = 0x1c, ModuleHandle = 0x1e,
                   Queue = 0x20, Parent = 0x22, SignalType = 0x24, SignalHandler = 0x26, SignalFunction = 0x2a, NotifyFunction = 0x2e,
                   Vectors = 0x32, Psp = 0x60, TransferArea = 0x62, Drive = 0x66, Directory = 0x67, YieldTo = 0xaa,
                   CodeAlias = 0xb0, Thunks = 0xb2, ModuleName = 0xf2, Mark = 0xfa, Size = 0x100;
constexpr unsigned DirectorySize = 65;
} // namespace tdb

// Offsets in the program segment prefix
namespace psp
{
constexpr unsigned Parent = 0x16, Handles = 0x18, Environment = 0x2c, HandleCount = 0x32, HandlePointer = 0x34,
                   ShowBlock = 0x5c, ShowCommand = 0x5e, SecondName = 0x6c, CommandLine = 0x80, Size = 0x100;
} // namespace psp

// The text at 80h of a PSP: its length and the characters.
using CommandLine = std::array<uint8_t, 0x80>;

// Unwinds the host's stack of a task that ends in the middle of anything.
struct TaskEnd
{
    static constexpr uint16_t AfterFault = 0xffff;
    uint16_t exit_value;
};

// The same when all of Windows ends.
struct WindowsEnd
{
};

struct Task
{
    uint16_t handle = 0; // the selector of its database
    uint16_t psp = 0, instance = 0;
    Module *module = nullptr;
    bool leaves = false; // it is ending, and no longer counted
    // Libraries that came with the program and have not started yet
    std::vector<Module *> to_start;

    // Its own stack for C++: a function it called may still be waiting there
    // when other tasks run.
    ucontext_t context = {};
    void *host_stack = nullptr;
    // The guest's state while other tasks run
    Registers registers;
    user_fpregs_struct fpu = {};
};

} // namespace neo3x
