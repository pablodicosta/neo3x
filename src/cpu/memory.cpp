// SPDX-License-Identifier: GPL-2.0-or-later
#include "cpu/memory.h"
#include <cerrno>
#include <cstring>
#include <string>
#include <sys/mman.h>

namespace neo3x
{

bool GuestMemory::Create(std::string &error)
{
    void *wanted = reinterpret_cast<void *>(HostBase);
    // Executable as a whole: what is code and what is data is up to the
    // guest's descriptors.
    void *block = mmap(wanted, Size, PROT_READ | PROT_WRITE | PROT_EXEC,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
    if (block != wanted)
    {
        error = std::string("cannot reserve 64 MB of memory at address 10000000h, where Windows' code has to be: ") + std::strerror(errno);
        return false;
    }
    created = true;
    return true;
}

GuestMemory::~GuestMemory()
{
    if (created)
        munmap(reinterpret_cast<void *>(HostBase), Size);
}

} // namespace neo3x
