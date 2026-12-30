// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace neo3x
{

class Kernel;

// The text of an atom of this data segment; "#42" for a number
std::string AtomName(Kernel &kernel, uint16_t data_segment, uint16_t atom);

} // namespace neo3x
