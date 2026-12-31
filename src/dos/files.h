// SPDX-License-Identifier: GPL-2.0-or-later
// The drives as DOS sees them: C:, a folder of the host, and more that are given
// to neo3x. DOS (dos.h) and KERNEL's own file functions use them.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>
#include "dos/disk.h"

namespace neo3x
{

// Where a program's relative names begin.
struct Place
{
    unsigned drive = 2;    // 0 is A:
    std::string directory; // of this drive, without the first backslash
};

class Files
{
  public:
    static constexpr unsigned DriveC = 2, DriveCount = 26;
    // Numbered as GetDriveType tells them
    enum class Kind : uint16_t
    {
        None = 0,
        Floppy = 2,
        HardDisk = 3,
        CdRom = 4, // which it takes for a drive of a network
    };

    // The folder that is drive C:
    explicit Files(const std::filesystem::path &folder);
    // One more drive, empty at first, or no change if there is one. For any thread.
    void AddDrive(unsigned drive, Kind kind);
    // Another disk in the drive, or none. For any thread.
    void Insert(unsigned drive, std::shared_ptr<Disk> disk);
    Kind KindOf(unsigned drive) const;
    // Whether its disk can be taken out
    bool IsRemovable(unsigned drive) const { return KindOf(drive) == Kind::Floppy || KindOf(drive) == Kind::CdRom; }
    // PathNotFound: there is no such drive. NotReady: it is empty.
    DosError DiskIn(unsigned drive, std::shared_ptr<Disk> &disk) const;
    // Whether another disk came into the drive since the last question
    bool TakeChange(unsigned drive);
    // Which drive the last NotReady or WriteProtected is about
    unsigned FailedDrive() const { return failed_drive; }

    // "sub\..\x.txt" -> "C:\WINDOWS\X.TXT". Wildcards stay. A name with another drive
    // than the place's begins at its root.
    static DosError FullPath(const Place &place, std::string_view name, std::string &full);
    // The host's file for a full path. FileNotFound: only the last part is
    // missing, and `host` is what it would be called.
    DosError Locate(const std::string &full, std::filesystem::path &host) const;
    bool Exists(const std::string &full) const;
    bool IsDirectory(const std::string &full) const;
    // All of a file; nothing if it cannot be read
    std::vector<uint8_t> Contents(const std::string &full) const;

    DosError Attributes(const std::string &full, unsigned &attributes) const;
    DosError SetAttributes(const std::string &full, unsigned attributes) const;
    DosError Open(const std::string &full, Disk::Access access, std::shared_ptr<DiskFile> &file) const;
    DosError Create(const std::string &full, unsigned attributes, bool only_new, std::shared_ptr<DiskFile> &file) const;
    // The whole text of a file, old or new, without waiting for the disk. Whoever
    // uses the file before it is written waits.
    DosError WriteLater(const std::string &full, const std::string &text) const;
    // Waits until all is written. Then nothing more is.
    void EndWriting() const;
    DosError Remove(const std::string &full) const;
    DosError Rename(const std::string &from, const std::string &to) const;
    DosError MakeDirectory(const std::string &full) const;
    DosError RemoveDirectory(const std::string &full) const;

    // The entries that match a full path with wildcards.
    // Those that are hidden, system or directories only if `attributes` asks.
    DosError List(const std::string &pattern, unsigned attributes, std::vector<FileInfo> &found) const;
    // Writing to the disk in this drive fails with this.
    DosError Protected(unsigned drive) const;

    // The device a name stands for whatever its directory: "NUL", "CON", ...
    static bool IsDevice(std::string_view full);

  private:
    struct Drive
    {
        Kind kind = Kind::None;
        std::shared_ptr<Disk> disk;
        bool changed = false;
    };
    DosError DiskOf(const std::string &full, std::shared_ptr<Disk> &disk) const;
    template <typename Change> DosError Write(const std::string &full, Change change) const;

    mutable std::mutex mutex; // for the drives
    std::array<Drive, DriveCount> drives;
    mutable unsigned failed_drive = 0;
};

} // namespace neo3x
