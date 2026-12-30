// SPDX-License-Identifier: GPL-2.0-or-later
// A disk that takes its time, for a neo3x that test_kernel.py starts with this
// library in LD_PRELOAD: the writing of settings (LateWriter, src/dos) takes half a second.
#include <chrono>
#include <cstddef>
#include <sys/types.h>
#include <sys/uio.h>
#include <thread>
#include <unistd.h>

ssize_t pwrite(int descriptor, const void *data, size_t size, off_t at)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    const iovec all = {const_cast<void *>(data), size};
    return pwritev(descriptor, &all, 1, at);
}
