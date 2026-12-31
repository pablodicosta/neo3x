// SPDX-License-Identifier: GPL-2.0-or-later
// neo3x: Windows 3.1 on Linux x86-64 as an ordinary process. The original
// USER, GDI and programs run natively; KERNEL, DOS and the drivers underneath
// them are neo3x's own.
#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <signal.h>
#include <string>
#include <thread>
#include "drivers/screen.h"
#include "host/input_script.h"
#include "host/sound.h"
#include "host/window.h"
#include "kernel/kernel.h"
#include "version.h"

namespace {

void Usage(std::FILE *out)
{
    std::fprintf(out,
                 "usage: neo3x --machine DIR [options]\n"
                 "       neo3x --version\n"
                 "\n"
                 "  --machine DIR   a folder made by setup/neo3x_setup.py; its drive_c is drive C:\n"
                 "  --program PATH  runs this Windows program, as 'C:\\WINDOWS\\CALC.EXE', in place of the\n"
                 "                  desktop (the shell in the machine's SYSTEM.INI: Program Manager)\n"
                 "  --size WxH      the pixels of the screen, at least 640x480; without this 1024x768\n"
                 "  --colors 256    a screen with a palette of 256 colours, as many games want it;\n"
                 "                  without this each pixel can have any colour\n"
                 "\n"
                 "For tests:\n"
                 "  --headless      opens no window, and uses no sound card and no microphone\n"
                 "  --sound FILE    writes the sound into this .WAV file, and does not play it\n"
                 "  --kernel-only   starts without GDI and USER, and without a window. This runs\n"
                 "                  programs that need only KERNEL, DOS and the drivers.\n"
                 "  --microphone FILE\n"
                 "                  a program that records hears this .WAV file\n"
                 "  --input-script FILE\n"
                 "                  does what the lines of a file say, or - for the standard input:\n"
                 "                  \"keys 1E 9E\" (scan codes), \"mouse 5 -3\" (to the right, down),\n"
                 "                  \"pointer 100 50\" (to this pixel), \"buttons 1\" (1 left, 2 right),\n"
                 "                  \"joystick 0 -32767 1\" (to the right, down, its buttons),\n"
                 "                  \"idle\" (waits until Windows has nothing to do), \"picture FILE\"\n"
                 "                  (writes the screen as a PPM image), \"quit\" (ends neo3x)\n"
                 "  --trace         writes to stderr: each call of KERNEL, the drivers and DOS, and those\n"
                 "                  that programs and libraries make of each other's functions\n"
                 "  --move-memory   moves every block of memory that may move, as often as it can, to\n"
                 "                  find code that keeps an old address\n");
}

int WrongUsage(const std::string &what)
{
    std::fprintf(stderr, "neo3x: %s\n\n", what.c_str());
    Usage(stderr);
    return 2;
}

struct Options
{
    std::string machine, program, input_script, size, colors, sound, microphone;
    bool headless = false, kernel_only = false, move_memory = false, trace = false;
};

// False with the reason if there is an option that nobody knows
bool Parse(int count, char **arguments, Options &options, std::string &error)
{
    struct
    {
        const char *name;
        bool *flag;
        std::string *value;
    } const known[] = {{"--machine", nullptr, &options.machine},
                       {"--program", nullptr, &options.program},
                       {"--input-script", nullptr, &options.input_script},
                       {"--size", nullptr, &options.size},
                       {"--colors", nullptr, &options.colors},
                       {"--sound", nullptr, &options.sound},
                       {"--microphone", nullptr, &options.microphone},
                       {"--headless", &options.headless, nullptr},
                       {"--kernel-only", &options.kernel_only, nullptr},
                       {"--move-memory", &options.move_memory, nullptr},
                       {"--trace", &options.trace, nullptr}};
    for (int i = 0; i < count; ++i)
    {
        const std::string option = arguments[i];
        const auto *const found = std::find_if(std::begin(known), std::end(known), [&](const auto &one) { return option == one.name; });
        if (found == std::end(known))
            error = "there is no option " + option;
        else if (found->flag)
            *found->flag = true;
        else if (++i == count)
            error = option + " needs a value after it";
        else
            *found->value = arguments[i];
        if (!error.empty())
            return false;
    }
    return true;
}

bool SetScreenSize(neo3x::Screen &screen, const std::string &size, neo3x::Screen::Kind kind)
{
    using neo3x::Screen;
    int width = Screen::UsualWidth, height = Screen::UsualHeight, used = 0;
    if (!size.empty() && (std::sscanf(size.c_str(), "%dx%d%n", &width, &height, &used) != 2 || size_t(used) != size.size() || width < Screen::LeastWidth ||
        width > Screen::MostWidth || height < Screen::LeastHeight || height > Screen::MostHeight))
        return false;
    screen.SetSize(width, height, kind);
    return true;
}

// Runs Windows. Returns the exit code of neo3x.
int RunWindows(neo3x::Kernel &kernel, const std::string &program)
{
    std::string error;
    if (kernel.Run(program, error))
        return 0;
    std::fprintf(stderr, "neo3x: %s\n", error.c_str());
    // A shell removes the \ of a path that is not in quotes.
    if (program.find('\\') == std::string::npos && program.find_first_of(":/") != std::string::npos)
        std::fprintf(stderr, "       Write the path as Windows sees it, in single quotes, for example 'C:\\WINDOWS\\CALC.EXE'\n");
    return 1;
}

// Like a PC that is switched off: Windows still runs in its thread. But what
// KERNEL has to write into .INI files is written.
[[noreturn]] void SwitchOff(const neo3x::Kernel &kernel)
{
    kernel.dos.files.EndWriting();
    std::_Exit(0);
}

// Ctrl-C and the like. No thread gets them: 16-bit code has no stack for a
// handler. EndAtSignals waits for them.
sigset_t HoldBackSignals()
{
    sigset_t signals;
    sigemptyset(&signals);
    for (const int signal : {SIGINT, SIGTERM, SIGHUP})
        sigaddset(&signals, signal);
    pthread_sigmask(SIG_BLOCK, &signals, nullptr);
    return signals;
}

// One of them ends neo3x when what KERNEL has to write is written; a second
// one ends it at once.
void EndAtSignals(const neo3x::Kernel &kernel, sigset_t signals)
{
    std::thread([&kernel, signals] {
        int signal = 0;
        sigwait(&signals, &signal);
        pthread_sigmask(SIG_UNBLOCK, &signals, nullptr);
        kernel.dos.files.EndWriting();
        raise(signal);
    }).detach();
}

} // namespace

int main(int argc, char **argv)
{
    const std::string first = argc > 1 ? argv[1] : "";
    if (first == "--version")
    {
        std::printf("neo3x %s\n", NEO3X_VERSION);
        return 0;
    }
    if (first == "--help" || first == "-h")
    {
        Usage(stdout);
        return 0;
    }
    Options options;
    std::string error;
    if (!Parse(argc - 1, argv + 1, options, error))
        return WrongUsage(error);
    if (options.machine.empty())
        return WrongUsage("--machine DIR is missing: the machine to run");
    if (options.kernel_only && options.program.empty())
        return WrongUsage("--kernel-only needs --program PATH: the desktop does not run without GDI and USER");
    const std::filesystem::path drive_c = std::filesystem::path(options.machine) / "drive_c";
    if (!std::filesystem::is_directory(drive_c))
    {
        std::fprintf(stderr, "neo3x: %s is not a machine: %s. setup/neo3x_setup.py makes machines.\n", options.machine.c_str(),
                     std::filesystem::exists(options.machine) ? "it has no folder drive_c" : "there is no such folder");
        return 2;
    }
    const sigset_t signals = HoldBackSignals(); // before there are other threads
    neo3x::Kernel kernel(drive_c);
    EndAtSignals(kernel, signals);
    kernel.heap.move_always = options.move_memory;
    kernel.kernel_only = options.kernel_only;
    kernel.trace = options.trace;
    const auto screen = kernel.drivers->display.screen;
    const auto input = kernel.drivers->input;
    if (!options.colors.empty() && options.colors != "256")
        return WrongUsage("--colors " + options.colors + ": the only number is 256; without --colors each pixel can have any colour");
    if (!SetScreenSize(*screen, options.size, options.colors.empty() ? neo3x::Screen::Kind::Colors : neo3x::Screen::Kind::Palette))
        return WrongUsage("--size " + options.size + ": a size is, for example, 800x600; at least 640x480 and at most 4096x4096");
    if (!options.input_script.empty() && !neo3x::StartInputScript(options.input_script, input, screen, [&] { SwitchOff(kernel); }))
    {
        std::fprintf(stderr, "neo3x: cannot read the input script %s: %s\n", options.input_script.c_str(), std::strerror(errno));
        return 2;
    }
    const bool silent = options.headless || options.kernel_only;
    if (!neo3x::StartSound(kernel.drivers->wave_out.player, options.sound, silent))
    {
        std::fprintf(stderr, "neo3x: cannot write the sound into %s: %s\n", options.sound.c_str(), std::strerror(errno));
        return 2;
    }
    if (!neo3x::StartMicrophone(kernel.drivers->wave_in.recorder, options.microphone, silent, error))
    {
        std::fprintf(stderr, "neo3x: cannot read the sound file %s: %s\n", options.microphone.c_str(), error.c_str());
        return 2;
    }
    if (silent)
        return RunWindows(kernel, options.program);
    int exit_code = 0;
    bool closed = false;
    if (!neo3x::RunInWindow(screen, input, [&] { exit_code = RunWindows(kernel, options.program); }, closed, error))
    {
        std::fprintf(stderr, "neo3x: cannot open a window: %s\n", error.c_str());
        return 1;
    }
    if (closed)
        SwitchOff(kernel);
    return exit_code;
}
