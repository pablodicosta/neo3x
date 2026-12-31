// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>

namespace neo3x
{

// Samples as Windows has them: 8 bits from 0 to 255, or 16 with a sign
struct SoundFormat
{
    unsigned rate = 11025, channels = 1, bits = 8;
    size_t FrameBytes() const { return size_t(channels) * bits / 8; }
};

} // namespace neo3x
