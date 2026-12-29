// SPDX-License-Identifier: GPL-2.0-or-later
// neo3x: Windows 3.1 on Linux x86-64 as an ordinary process. The original
// USER, GDI and programs run natively; KERNEL, DOS and the drivers underneath
// them are neo3x's own. This is the start of the host; it grows with the
// milestones in docs/ARCHITECTURE.md.
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

#include "host/input_script.h"
#include "kernel/kernel.h"
#include "version.h"

namespace {

void Usage(std::FILE *out)
{
    std::fprintf(out,
                 "usage: neo3x --machine DIR --program PATH [options]\n"
                 "       neo3x --version\n"
                 "\n"
                 "  --machine DIR   a folder made by neo3x-setup; its drive_c is drive C:\n"
                 "  --program PATH  the Windows program to run, as 'C:\\WINDOWS\\CALC.EXE'. The desktop does\n"
                 "                  not start yet: Windows starts up to the display driver, which is\n"
                 "                  still missing.\n"
                 "  --kernel-only   starts without GDI and USER. This runs programs that need only\n"
                 "                  KERNEL, DOS and the drivers.\n"
                 "  --input-script FILE\n"
                 "                  for tests: keys and mouse movements from a file, or - for the\n"
                 "                  standard input. A line is \"keys 1E 9E\" (scan codes), \"mouse 5 -3\"\n"
                 "                  (to the right, down) or \"buttons 1\" (1 left, 2 right).\n"
                 "  --trace         writes each call of KERNEL and the drivers to stderr\n"
                 "  --move-memory   for tests: moves every block of memory that may move, as often as\n"
                 "                  it can, to find code that keeps an old address\n");
}

int WrongUsage(const std::string &what)
{
    std::fprintf(stderr, "neo3x: %s\n\n", what.c_str());
    Usage(stderr);
    return 2;
}

} // namespace

int main(int argc, char **argv)
{
    std::string machine, program, input_script;
    bool move_memory = false, kernel_only = false, trace = false;
    for (int i = 1; i < argc; ++i)
    {
        const std::string option = argv[i];
        if (option == "--version")
        {
            std::printf("neo3x %s\n", NEO3X_VERSION);
            return 0;
        }
        if (option == "--help" || option == "-h")
        {
            Usage(stdout);
            return 0;
        }
        if (option == "--move-memory")
            move_memory = true;
        else if (option == "--kernel-only")
            kernel_only = true;
        else if (option == "--trace")
            trace = true;
        else if (option == "--machine" || option == "--program" || option == "--input-script")
        {
            if (i + 1 == argc)
                return WrongUsage(option + " needs a value after it");
            (option == "--machine" ? machine : option == "--program" ? program : input_script) = argv[++i];
        }
        else
            return WrongUsage("there is no option " + option);
    }
    if (machine.empty())
        return WrongUsage("--machine DIR is missing: the machine to run");
    if (program.empty())
        return WrongUsage("--program PATH is missing: the desktop does not start yet, only single programs do");
    const std::filesystem::path drive_c = std::filesystem::path(machine) / "drive_c";
    if (!std::filesystem::is_directory(drive_c))
    {
        std::fprintf(stderr, "neo3x: %s is not a machine: %s. setup/neo3x_setup.py makes machines.\n", machine.c_str(),
                     std::filesystem::exists(machine) ? "it has no folder drive_c" : "there is no such folder");
        return 2;
    }
    neo3x::Kernel kernel(drive_c);
    kernel.heap.move_always = move_memory;
    kernel.kernel_only = kernel_only;
    kernel.trace = trace;
    if (!input_script.empty() && !neo3x::ReadInputScript(input_script, kernel.drivers->input))
    {
        std::fprintf(stderr, "neo3x: cannot read the input script %s: %s\n", input_script.c_str(), std::strerror(errno));
        return 2;
    }
    std::string error;
    if (!kernel.Run(program, error))
    {
        std::fprintf(stderr, "neo3x: %s\n", error.c_str());
        // A shell removes the \ of a path that is not in quotes.
        if (program.find('\\') == std::string::npos && program.find_first_of(":/") != std::string::npos)
            std::fprintf(stderr, "       Write the path as Windows sees it, in single quotes, for example 'C:\\WINDOWS\\CALC.EXE'\n");
        return 1;
    }
    return 0;
}
