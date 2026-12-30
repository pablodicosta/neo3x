// SPDX-License-Identifier: GPL-2.0-or-later
// The length of 16-bit instructions that a program can do without: those that
// read or write memory with a mode byte, or load a segment register.
#pragma once
#include <array>
#include <cstdint>

namespace neo3x
{

constexpr unsigned LongestInstruction = 15; // bytes

// 0 for all others: they cannot be skipped. Which ones KRNL386 skips is in
// docs/KERNEL.md, "Boxes for errors".
unsigned SkippableLength(const std::array<uint8_t, LongestInstruction> &code);

} // namespace neo3x
