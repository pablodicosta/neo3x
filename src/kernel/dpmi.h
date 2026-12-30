// SPDX-License-Identifier: GPL-2.0-or-later
// What INT 31h and TOOLHELP share.
#pragma once
#include <cstdint>

namespace neo3x
{

class GlobalHeap;

constexpr uint32_t PageSize = 0x1000;

// The first numbers of INT 31h 0500h, which MemManInfo tells too: the largest
// free block in bytes, and what is free in pages. Most are not known.
void TellFreeMemory(const GlobalHeap &heap, uint8_t *at, unsigned count);

} // namespace neo3x
