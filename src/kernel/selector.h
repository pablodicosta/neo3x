// SPDX-License-Identifier: GPL-2.0-or-later
// What KERNEL's functions for selectors and those of INT 31h share.
#pragma once
#include <cstdint>
#include "cpu/ldt.h"

namespace neo3x
{

class Kernel;

// Bits of a descriptor's byte 5 (type) and, above them, byte 6
namespace rights
{
constexpr unsigned Used = 1, WriteOrRead = 2, ExpandsDown = 4, IsCode = 8, IsSegment = 0x10, Ring3 = 0x60, Present = 0x80,
                   IsBig = 0x4000, InPages = 0x8000;
}
// Without the ring, and whether it is present and was used
uint16_t RightsOf(const Segment &segment);
// The same bits, but not the unit of the limit
void SetRights(Segment &segment, uint16_t value);

// So many selectors in a row, each for one byte at 0; the first one, or 0
uint16_t AllocSelectorArray(Kernel &kernel, uint16_t count);

} // namespace neo3x
