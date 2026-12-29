// SPDX-License-Identifier: GPL-2.0-or-later
// neo3x: Windows 3.1 on Linux x86-64 as an ordinary process. The original
// USER, GDI and programs run natively; KERNEL, DOS and the drivers underneath
// them are neo3x's own. This is the start of the host; it grows with the
// milestones in docs/ARCHITECTURE.md.
#include <cstdio>
#include <cstring>

#include "version.h"

namespace {

void Usage(std::FILE *out)
{
    std::fprintf(out,
                 "usage: neo3x --machine DIR [--headless] [--screenshot FILE] [--input-script FILE] [--trace]\n"
                 "       neo3x --version\n");
}

} // namespace

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i)
    {
        if (!std::strcmp(argv[i], "--version"))
        {
            std::printf("neo3x %s\n", NEO3X_VERSION);
            return 0;
        }
        if (!std::strcmp(argv[i], "--help") || !std::strcmp(argv[i], "-h"))
        {
            Usage(stdout);
            return 0;
        }
    }
    Usage(stderr);
    std::fprintf(stderr, "neo3x: starting Windows is not implemented yet.\n");
    return 2;
}
