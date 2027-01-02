// SPDX-License-Identifier: GPL-2.0-or-later
// DOS for Windows programs: INT 21h in protected mode. Files, directories,
// handles, the disk transfer area, the clock. What belongs to KERNEL (ending
// a program, memory, interrupt vectors) KERNEL serves before it asks here.
#pragma once
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include "cpu/guest.h"
#include "cpu/native_cpu.h"
#include "dos/disk.h"
#include "dos/files.h"

namespace neo3x
{

class Dos
{
  public:
    static constexpr unsigned StandardHandles = 5; // input, output, error, AUX, PRN
    static constexpr unsigned FirstHandles = 20;

    enum Access : unsigned // the low bits of the mode for opening
    {
        OnlyRead = 0,
        OnlyWrite = 1,
        ReadAndWrite = 2,
        AccessBits = 7,
    };
    // Whether DOS has a function with this number in AH. What it does not have is no error there, only AL is 0 (program `notdos`).
    static constexpr bool HasFunction(unsigned number) { return number != 0x6b && number <= 0x6c; }
    static constexpr unsigned SharingOf(unsigned mode) { return mode >> 4 & 7; }
    static constexpr unsigned LastSharing = 4; // nothing is denied to others
    struct OpenFile
    {
        std::shared_ptr<DiskFile> file;
        std::string path;
        bool readable = true, writable = true, device = false, created = false, written = false, time_set = false;
        unsigned access = ReadAndWrite, sharing = 0; // of the mode that it was opened with
        struct Range
        {
            uint64_t from = 0, count = 0;
        };
        std::vector<Range> locks;
        bool HasLock(uint64_t from, uint64_t count) const;
        void SetMode(unsigned mode);
    };

    // What DOS keeps for each program, by its PSP.
    struct Process
    {
        Place place;
        std::vector<std::shared_ptr<OpenFile>> handles;
        uint32_t transfer_area = 0; // a far pointer
    };

    Dos(Guest &owner, const std::filesystem::path &drive_c) : guest(owner), files(drive_c) {}

    // A program's record, as a copy of its parent's place and standard handles.
    Process &AddProcess(uint16_t psp, const Process *parent);
    void RemoveProcess(uint16_t psp) { processes.erase(psp); }
    // Whose files and directory the next calls use; false if there is none.
    bool Select(uint16_t psp);
    Process *current = nullptr;
    uint16_t current_psp = 0;
    // The current drive and directory of that program: C:\WINDOWS
    DosError GoTo(const std::string &full);

    // INT 21h with these registers; the result goes into them, with the carry
    // flag for an error. False for a function that DOS does not have here.
    bool Interrupt(Registers &r);

    // Does something with a disk. If the drive is empty, or the disk write-protected,
    // the user may change the disk, and it is done again (on_disk_error).
    DosError WithDisk(const std::function<DosError()> &work) const;
    // What a program is told if that did not help
    DosError AfterFailure(uint8_t function, DosError error) const;
    // INT 25h and 26h, for sectors: 0, or what goes into AX with the carry flag
    uint16_t Sectors(const Registers &r, bool write) const;
    // INT 13h
    void BiosDisk(Registers &r) const;
    // The BIOS's table for floppy drives, whose address is vector 1Eh; zero if there is no selector for it
    uint32_t DriveTable();

    // The same operations for KERNEL. Handles are those of the current program.
    DosError OpenPath(const std::string &full, unsigned mode, uint16_t &handle);
    DosError CreatePath(const std::string &full, unsigned attributes, bool only_new, uint16_t &handle, unsigned mode = ReadAndWrite);
    DosError Close(uint16_t handle);
    DosError Read(uint16_t handle, uint32_t pointer, uint32_t count, uint32_t &done);
    DosError Write(uint16_t handle, uint32_t pointer, uint32_t count, uint32_t &done);
    DosError Seek(uint16_t handle, int32_t distance, unsigned origin, uint32_t &position);
    OpenFile *File(uint16_t handle) const;
    static constexpr uint16_t CodePage = 437; // DOS's character set
    // The BIOS counts the ticks since midnight, there.
    static constexpr uint32_t BiosTicks = 0x46c, TicksOfDay = 0x1800b0;
    void SetTicks();
    void CountTick();
    // A program that changes the time changes the ticks, and the other way round. Not in Enhanced mode
    bool follows_ticks = true;
    std::string FullPathOf(std::string_view name, DosError &error) const;

    Guest &guest;
    Files files;
    // In Enhanced mode: files that are open twice are watched over (sharing.cpp). Without that everybody may open everything.
    bool has_share = false;
    // Asks the user, and says whether to try again. The error is NotReady or WriteProtected.
    std::function<bool(unsigned drive, DosError error)> on_disk_error = [](unsigned, DosError) { return false; };
    // Is told which file a program has written, made, removed or renamed.
    std::function<void(const std::string &)> on_change = [](const std::string &) {};

  private:
    struct Search
    {
        std::vector<FileInfo> found;
        size_t next = 0;
    };

    DosError Serve(Registers &r, bool &known);
    DosError PathAt(uint16_t selector, uint16_t offset, std::string &full) const;
    DosError AddHandle(std::shared_ptr<OpenFile> file, uint16_t &handle);
    DosError FindNext();
    DosError ExtendedOpen(Registers &r);
    // SHARE (sharing.cpp)
    template <typename Check> bool AnyOpen(const std::string &full, Check check) const;
    DosError CheckNotOpen(const std::string &full) const;
    DosError CheckSharing(const std::string &full, unsigned mode) const;
    DosError CheckLocks(const OpenFile &file, uint32_t count) const;
    DosError LockFile(const Registers &r);
    DosError DeviceControl(Registers &r, bool &known);
    // As programs give it: 1 is A:, 0 the current one
    unsigned DriveOf(uint8_t number) const { return number ? number - 1u : current->place.drive; }
    // The current directory of any drive; the root if the disk that is in it now has no such one
    std::string DirectoryOf(unsigned drive) const;
    void SelectDrive(unsigned drive);
    DosError ChangeDirectory(const std::string &full);
    DosError ShapeOf(unsigned drive, DiskShape &shape) const;
    // To the program, or from it: more than 64 KB go on in the next selector
    bool CopyBytes(std::vector<uint8_t> &all, uint32_t pointer, bool write) const;
    bool CopySectors(Disk &disk, uint32_t first, uint32_t count, uint32_t pointer, bool write) const;
    DosError DiskParameters(const Registers &r, unsigned drive) const;
    DosError DiskBlock(unsigned drive, uint32_t &block);
    DosError BlockFromParameters(const Registers &r) const;
    DosError TrackControl(const Registers &r, unsigned drive, bool &known);
    DosError FormatTrack(unsigned drive, unsigned track, unsigned head, unsigned count) const;
    DosError FreeSpace(Registers &r, unsigned drive) const;
    DosError TellKindOfDisk(Registers &r, unsigned drive);
    DosError FileTime(Registers &r);
    DosError FindByBlock(Registers &r, bool &known);
    DosError ChangeLabel(Registers &r, bool &known);
    timeval Now();
    timeval Clock() const;
    void FollowTicks();
    bool SetClock(const Registers &r, bool date);
    template <typename Copy>
    DosError Transfer(uint32_t pointer, uint32_t count, uint32_t &done, Copy copy) const;

    // How far the guest's clock, which a program may set, is ahead of the host's
    std::chrono::microseconds clock_ahead{0};
    uint32_t ticks = 0; // as they should be in the BIOS data
    // In the memory below 1 MB that DOS has on a PC
    static constexpr uint32_t OwnPlace = 0x700, OwnSize = 0x40, DriveTablePlace = 0x30;
    static constexpr uint8_t NewByte = 0xf6; // what a formatted disk is full of
    static constexpr uint16_t AtWork = 0x24, KindOfDisk = 0x25; // in it
    uint16_t OwnSegment();
    uint16_t own_selector = 0;
    unsigned format_sectors = 0; // in a track, as the program that formats a disk wants it; 0: as the disk has
    // Of the drives that are nobody's current one: all programs share them, as in DOS.
    std::array<std::string, Files::DriveCount> directories;
    std::map<uint16_t, Process> processes;
    std::map<uint32_t, Search> searches;
    uint32_t next_search = 1;
    DosError last_error = NoError;
};

} // namespace neo3x
