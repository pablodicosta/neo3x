// SPDX-License-Identifier: GPL-2.0-or-later
// neo3x: Windows 3.1 on Linux x86-64 as an ordinary process. The original
// USER, GDI and programs run natively; KERNEL, DOS and the drivers underneath
// them are neo3x's own.
#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <memory>
#include <mutex>
#include <signal.h>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>
#include "dos/disk.h"
#include "dos/files.h"
#include "dos/host_folder.h"
#include "dos/setup_batch.h"
#include "drivers/devices.h"
#include "drivers/screen.h"
#include "host/canvas.h"
#include "host/disks.h"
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
                 "  --floppy PATH   a disk for drive A:, an image or a folder of the host. Give it again for\n"
                 "                  each disk of a program, or name a folder with all images. The bar below\n"
                 "                  Windows' screen changes them while it runs, and has the CDs too.\n"
                 "                  Programs write to them, unless the file or folder is read-only.\n"
                 "  --cd PATH       a CD: an .ISO image, a .CUE sheet, or a folder. Its drive is D:\n"
                 "  --network       programs may use the network of this computer (WINSOCK.DLL), and so\n"
                 "                  the internet; without this they are told that it is not ready\n"
                 "  --standard      Windows runs in Standard mode, as with WIN /S; without this it is\n"
                 "                  386 Enhanced mode, as with WIN /3, which some programs want\n"
                 "  --drive E=DIR   this folder of the host is drive E:. Programs write to it.\n"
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
                 "                  \"disk PATH\" (as if dropped on the window), \"next-disk\", \"eject A\",\n"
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
    std::vector<std::string> floppies, cds, drives;
    bool headless = false, kernel_only = false, move_memory = false, network = false, standard = false, trace = false;
};

// False with the reason if there is an option that nobody knows
bool Parse(int count, char **arguments, Options &options, std::string &error)
{
    struct
    {
        const char *name;
        bool *flag;
        std::string *value;
        std::vector<std::string> *values = nullptr;
    } const known[] = {{"--machine", nullptr, &options.machine},
                       {"--program", nullptr, &options.program},
                       {"--input-script", nullptr, &options.input_script},
                       {"--size", nullptr, &options.size},
                       {"--colors", nullptr, &options.colors},
                       {"--sound", nullptr, &options.sound},
                       {"--microphone", nullptr, &options.microphone},
                       {"--floppy", nullptr, nullptr, &options.floppies},
                       {"--cd", nullptr, nullptr, &options.cds},
                       {"--drive", nullptr, nullptr, &options.drives},
                       {"--headless", &options.headless, nullptr},
                       {"--kernel-only", &options.kernel_only, nullptr},
                       {"--move-memory", &options.move_memory, nullptr},
                       {"--network", &options.network, nullptr},
                       {"--standard", &options.standard, nullptr},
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
        else if (found->values)
            found->values->emplace_back(arguments[i]);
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

std::filesystem::path DriveC(const Options &options) { return std::filesystem::path(options.machine) / "drive_c"; }

// "E=/home/me/things". False with the reason if it cannot be a drive
bool AddFolder(neo3x::Files &files, const std::string &wish, std::string &error)
{
    using neo3x::Files;
    const std::string folder = wish.size() > 2 && wish[1] == '=' ? wish.substr(2) : "";
    const unsigned drive = folder.empty() ? 0U : unsigned(neo3x::UpperCase(wish.substr(0, 1))[0] - 'A');
    std::error_code none;
    if (drive <= Files::DriveC || drive >= Files::DriveCount)
        error = "the letter of a drive from D to Z, = and a folder have to come after it, as in E=/home/me/things";
    else if (files.KindOf(drive) != Files::Kind::None)
        error = std::string("there is a drive ") + char('A' + drive) + ": already";
    else if (!std::filesystem::is_directory(folder, none))
        error = "there is no folder " + folder;
    if (!error.empty())
        return false;
    std::string label;
    neo3x::ShortName(std::filesystem::path(folder).filename().native(), label);
    files.AddDrive(drive, Files::Kind::HardDisk);
    files.Insert(drive, std::make_shared<neo3x::HostFolder>(folder, label));
    return true;
}

// The Windows that runs. When a program asks for that, it ends, and starts again with
// the same drives, window and sound.
class Session
{
  public:
    Session(const Options &wished, const neo3x::Devices &connected, std::shared_ptr<neo3x::Disks> own) : options(wished), devices(connected), disks(std::move(own)) {}

    // A PC with all its drives. False with the reason if one cannot be
    bool Build(std::string &error)
    {
        auto built = std::make_unique<neo3x::Kernel>(DriveC(options), devices);
        built->heap.move_always = options.move_memory;
        built->kernel_only = options.kernel_only;
        built->enhanced = !options.standard;
        built->trace = options.trace;
        for (const std::string &wish : options.drives)
            if (!AddFolder(built->dos.files, wish, error))
            {
                error.insert(0, "--drive " + wish + ": ");
                return false;
            }
        disks->ConnectTo(built->dos.files);
        const std::lock_guard lock(mutex);
        kernel = std::move(built);
        return true;
    }

    // Until Windows ends for good. Returns the exit code of neo3x.
    int Run()
    {
        using neo3x::Kernel;
        for (std::string program = options.program, error;;)
        {
            if (!kernel->Run(program, error))
            {
                std::fprintf(stderr, "neo3x: %s\n", error.c_str());
                // A shell removes the \ of a path that is not in quotes.
                if (program.find('\\') == std::string::npos && program.find_first_of(":/") != std::string::npos)
                    std::fprintf(stderr, "       Write the path as Windows sees it, in single quotes, for example 'C:\\WINDOWS\\CALC.EXE'\n");
                return 1;
            }
            const uint16_t code = kernel->exit_code;
            if (code == Kernel::StartAgainAfterProgram)
            {
                const std::string wanted = kernel->ProgramInBetween();
                if (!neo3x::FinishSetup(kernel->dos.files, wanted.substr(0, wanted.find(' '))))
                    std::fprintf(stderr, "neo3x: before Windows starts again, a program of DOS should run, which neo3x cannot do yet: %s\n", wanted.c_str());
            }
            else if (code != Kernel::StartAgain && code != Kernel::StartPcAgain)
                return 0;
            {
                const std::lock_guard lock(mutex);
                kernel.reset(); // what it has to write is written then
            }
            if (!Build(error))
            {
                std::fprintf(stderr, "neo3x: Windows cannot start again: %s\n", error.c_str());
                return 1;
            }
            if (!options.kernel_only) // then the desktop, as on a PC
                program.clear();
        }
    }

    // For neo3x's own bar: the small letters of Windows itself, or none if it has no such file
    neo3x::RasterFont Font() const
    {
        for (const char *const file : {"SSERIFE.FON", "SSERIFF.FON", "SSERIFG.FON", "VGASYS.FON"})
            if (neo3x::RasterFont font(kernel->dos.files.Contents(std::string(neo3x::Kernel::SystemDirectory) + "\\" + file)); !font.IsEmpty())
                return font;
        return {};
    }

    // Before neo3x ends while Windows runs: what KERNEL has to write into .INI files
    // is written. For any thread
    void EndWriting()
    {
        const std::lock_guard lock(mutex);
        if (kernel)
            kernel->dos.files.EndWriting();
    }
    // Like a PC that is switched off: Windows still runs in its thread.
    [[noreturn]] void SwitchOff()
    {
        EndWriting();
        std::_Exit(0);
    }

  private:
    const Options &options;
    const neo3x::Devices &devices;
    const std::shared_ptr<neo3x::Disks> disks;
    std::mutex mutex; // for others than the thread that runs Windows
    std::unique_ptr<neo3x::Kernel> kernel;
};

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
void EndAtSignals(Session &session, sigset_t signals)
{
    std::thread([&session, signals] {
        int signal = 0;
        sigwait(&signals, &signal);
        pthread_sigmask(SIG_UNBLOCK, &signals, nullptr);
        session.EndWriting();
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
    if (!std::filesystem::is_directory(DriveC(options)))
    {
        std::fprintf(stderr, "neo3x: %s is not a machine: %s. setup/neo3x_setup.py makes machines.\n", options.machine.c_str(),
                     std::filesystem::exists(options.machine) ? "it has no folder drive_c" : "there is no such folder");
        return 2;
    }
    const sigset_t signals = HoldBackSignals(); // before there are other threads
    neo3x::Devices devices;
    devices.network = options.network;
    const auto disks = std::make_shared<neo3x::Disks>();
    for (const auto &[kind, given] : {std::pair(neo3x::Files::Kind::Floppy, &options.floppies), std::pair(neo3x::Files::Kind::CdRom, &options.cds)})
        if (!disks->Add(kind, {given->begin(), given->end()}, error))
        {
            std::fprintf(stderr, "neo3x: %s\n", error.c_str());
            return 2;
        }
    Session session(options, devices, disks);
    if (!session.Build(error))
        return WrongUsage(error);
    EndAtSignals(session, signals);
    if (!options.colors.empty() && options.colors != "256")
        return WrongUsage("--colors " + options.colors + ": the only number is 256; without --colors each pixel can have any colour");
    if (!SetScreenSize(*devices.screen, options.size, options.colors.empty() ? neo3x::Screen::Kind::Colors : neo3x::Screen::Kind::Palette))
        return WrongUsage("--size " + options.size + ": a size is, for example, 800x600; at least 640x480 and at most 4096x4096");
    if (!options.input_script.empty() && !neo3x::StartInputScript(options.input_script, devices.input, devices.screen, disks, [&] { session.SwitchOff(); }))
    {
        std::fprintf(stderr, "neo3x: cannot read the input script %s: %s\n", options.input_script.c_str(), std::strerror(errno));
        return 2;
    }
    const bool silent = options.headless || options.kernel_only;
    if (!neo3x::StartSound(devices.player, options.sound, silent))
    {
        std::fprintf(stderr, "neo3x: cannot write the sound into %s: %s\n", options.sound.c_str(), std::strerror(errno));
        return 2;
    }
    if (!neo3x::StartMicrophone(devices.recorder, options.microphone, silent, error))
    {
        std::fprintf(stderr, "neo3x: cannot read the sound file %s: %s\n", options.microphone.c_str(), error.c_str());
        return 2;
    }
    if (silent)
        return session.Run();
    int exit_code = 0;
    bool closed = false;
    if (!neo3x::RunInWindow(devices.screen, devices.input, disks, session.Font(), [&] { exit_code = session.Run(); }, closed, error))
    {
        std::fprintf(stderr, "neo3x: cannot open a window: %s\n", error.c_str());
        return 1;
    }
    if (closed)
        session.SwitchOff();
    return exit_code;
}
