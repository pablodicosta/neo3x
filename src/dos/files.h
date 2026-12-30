// SPDX-License-Identifier: GPL-2.0-or-later
// DOS's view of a host folder: drive C: with 8.3 names, where upper and lower
// case are the same. DOS (dos.h) and KERNEL's own file functions use it.
#pragma once
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "dos/late_writer.h"

namespace neo3x
{

// DOS's error codes; 0 is success.
enum DosError : uint16_t
{
    NoError = 0,
    BadFunction = 1,
    FileNotFound = 2,
    PathNotFound = 3,
    TooManyFiles = 4,
    AccessDenied = 5,
    BadHandle = 6,
    NotEnoughMemory = 8,
    BadDrive = 15,
    IsCurrentDirectory = 16,
    NoMoreFiles = 18,
    FileExists = 80,
};

enum DosAttribute : unsigned
{
    ReadOnly = 1,
    Hidden = 2,
    System = 4,
    VolumeLabel = 8,
    Directory = 0x10,
    Archive = 0x20,
};

struct DosTime
{
    uint16_t time = 0, date = 0;
    static DosTime From(std::time_t seconds);
    std::time_t Seconds() const;
};

struct FileInfo
{
    std::string name; // 8.3, in upper case
    unsigned attributes = 0;
    DosTime time;
    uint32_t size = 0;
};

// Where a program's relative names begin.
struct Place
{
    unsigned drive = 2;    // 0 is A:
    std::string directory; // of drive C:, without the first backslash
};

class Files
{
  public:
    static constexpr unsigned DriveC = 2;
    // What GetDriveType says: 3 for a hard disk, 0 for no such drive
    static uint16_t DriveKind(unsigned drive) { return drive == DriveC ? 3 : 0; }

    explicit Files(std::filesystem::path folder) : root(std::move(folder)) {}

    // "sub\..\x.txt" -> "C:\WINDOWS\X.TXT". Wildcards stay.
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
    // flags are those of open(2).
    DosError Open(const std::string &full, int flags, int &descriptor) const;
    DosError Create(const std::string &full, unsigned attributes, bool only_new, int &descriptor) const;
    // The whole text of a file, old or new, without waiting for the disk. Whoever
    // uses the file before it is written waits.
    DosError WriteLater(const std::string &full, std::string text) const;
    // Waits until all is written. Then nothing more is.
    void EndWriting() const { writer.End(); }
    DosError Remove(const std::string &full) const;
    DosError Rename(const std::string &from, const std::string &to) const;
    DosError MakeDirectory(const std::string &full) const;
    DosError RemoveDirectory(const std::string &full) const;

    // The entries that match a full path with wildcards, sorted by name.
    // Those that are hidden, system or directories only if `attributes` asks.
    DosError List(const std::string &pattern, unsigned attributes, std::vector<FileInfo> &found) const;
    void Space(uint64_t &total, uint64_t &free) const;

    // The device a name stands for whatever its directory: "NUL", "CON", ...
    static bool IsDevice(std::string_view full);

  private:
    // Locate, for a file that may not be written yet
    DosError Find(const std::string &full, std::filesystem::path &host) const;

    std::filesystem::path root;
    mutable LateWriter writer;
};

} // namespace neo3x
