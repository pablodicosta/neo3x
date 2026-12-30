// SPDX-License-Identifier: GPL-2.0-or-later
// Numbers in guest memory and in files: little-endian, at any address.
#pragma once
#include <cstdint>
#include <cstring>

namespace neo3x
{

template <typename T> T Load(const uint8_t *at)
{
    T value;
    std::memcpy(&value, at, sizeof value);
    return value;
}

inline uint16_t Load16(const uint8_t *at) { return Load<uint16_t>(at); }
inline uint32_t Load32(const uint8_t *at) { return Load<uint32_t>(at); }
inline void Store16(uint8_t *at, unsigned value)
{
    const auto word = uint16_t(value);
    std::memcpy(at, &word, sizeof word);
}
inline void Store32(uint8_t *at, uint32_t value) { std::memcpy(at, &value, sizeof value); }

// selector:offset as one number, as 16-bit code pushes it.
constexpr uint32_t FarPointer(uint16_t selector, unsigned offset) { return uint32_t(selector) << 16 | (offset & 0xffff); }
constexpr uint16_t Selector(uint32_t pointer) { return uint16_t(pointer >> 16); }

} // namespace neo3x
