// SPDX-License-Identifier: GPL-2.0-or-later
// The guest's memory: one block of the host's address space below 4 GB.
// Guest linear address 0 is host address GuestMemory::HostBase.
#pragma once
#include <cstdint>
#include <string>

namespace neo3x
{

class GuestMemory
{
  public:
    static constexpr uint64_t HostBase = 0x10000000;
    static constexpr uint32_t Size = 64u << 20;

    GuestMemory() = default;
    GuestMemory(const GuestMemory &) = delete;
    GuestMemory &operator=(const GuestMemory &) = delete;
    ~GuestMemory();

    // Reserves the block, zeroed. False with a reason if the host has
    // something there already.
    bool Create(std::string &error);

    uint8_t *At(uint32_t linear) const { return reinterpret_cast<uint8_t *>(HostBase + linear); }
    static bool Contains(uint64_t linear, uint64_t size) { return linear <= Size && size <= Size - linear; }

  private:
    bool created = false;
};

} // namespace neo3x
