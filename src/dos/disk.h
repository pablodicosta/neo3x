// SPDX-License-Identifier: GPL-2.0-or-later
// What can be in a drive: a folder of the host (host_folder.h), or the image of a
// floppy or a CD (floppy_image.h, cd_image.h), which nothing here ever writes.
//
// Paths on a disk have 8.3 names in upper case, no drive and no \ at the
// beginning: "WINDOWS\WIN.INI"; "" is the root.
#pragma once
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <sys/types.h>
#include <utility>
#include <vector>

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
    BadAccess = 12,
    BadDrive = 15,
    IsCurrentDirectory = 16,
    NotSameDrive = 17,
    NoMoreFiles = 18,
    // These two are for the user, who can change the disk: see Dos::Interrupt.
    WriteProtected = 19,
    NotReady = 21,
    SharingViolation = 32, // someone else has the file open, and not in a way that goes together (sharing.cpp)
    LockViolation = 33,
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

// How the sectors of a disk are used, as DOS tells it
struct DiskShape
{
    uint32_t sectors = 0;
    unsigned sector_size = 512, cluster_sectors = 1, reserved = 1, fats = 2, root_entries = 0, fat_sectors = 0, track_sectors = 0, heads = 0;
    uint8_t medium = 0;
    // From and to the parameters that the first sector has from byte 11 on
    static DiskShape From(const uint8_t *parameters);
    void StoreTo(uint8_t *parameters) const;
    unsigned RootSector() const { return reserved + fats * fat_sectors; }
    unsigned FirstDataSector() const { return RootSector() + (root_entries * 32 + sector_size - 1) / sector_size; }
    unsigned Clusters() const { return sectors > FirstDataSector() ? (sectors - FirstDataSector()) / cluster_sectors : 0; }
};

// One that is open
class DiskFile
{
  public:
    DiskFile() = default;
    virtual ~DiskFile() = default;
    DiskFile(const DiskFile &) = delete;
    DiskFile &operator=(const DiskFile &) = delete;
    // As read(2), write(2) and lseek(2)
    virtual ssize_t Read(uint8_t *at, size_t size) = 0;
    virtual ssize_t Write(const uint8_t *at, size_t size) = 0;
    virtual int64_t Seek(int64_t distance, int origin) = 0;
    // Nothing is behind its place any more.
    virtual bool EndHere() = 0;
    virtual DosTime Time() const = 0;
    virtual bool SetTime(std::time_t seconds) = 0;
    // Whether the disk is, not the file
    virtual bool IsProtected() const { return false; }
};

// A file of the host
class HostFile final : public DiskFile
{
  public:
    HostFile(int opened, bool on_protected) : descriptor(opened), is_protected(on_protected) {}
    ~HostFile() override;
    ssize_t Read(uint8_t *at, size_t size) override;
    ssize_t Write(const uint8_t *at, size_t size) override;
    int64_t Seek(int64_t distance, int origin) override;
    bool EndHere() override;
    DosTime Time() const override;
    bool SetTime(std::time_t seconds) override;
    bool IsProtected() const override { return is_protected; }

  private:
    int descriptor;
    bool is_protected;
};

// A file in an image, which stays there until it is closed, also when another disk is in the drive
class ImageFile final : public DiskFile
{
  public:
    // Copies this many bytes from this place of the file. False if the image has no more.
    using Copy = std::function<bool(uint32_t offset, uint8_t *at, size_t size)>;
    ImageFile(const FileInfo &file, Copy how) : info(file), copy(std::move(how)) {}
    ssize_t Read(uint8_t *at, size_t size) override;
    ssize_t Write(const uint8_t *, size_t) override { return -1; }
    int64_t Seek(int64_t distance, int origin) override;
    bool EndHere() override { return false; }
    DosTime Time() const override { return info.time; }
    bool SetTime(std::time_t) override { return false; }
    bool IsProtected() const override { return true; }

  private:
    FileInfo info;
    Copy copy;
    int64_t place = 0;
};

// A piece of a CD. A sector has 2352 bytes of sound, or 2048 of data.
struct CdTrack
{
    static constexpr unsigned SectorBytes = 2352, DataBytes = 2048, SectorsInSecond = 75;
    unsigned number = 1;
    bool audio = false;
    uint32_t start = 0, length = 0; // in sectors
};

class Disk
{
  public:
    enum class Access
    {
        Read,
        Write,
        Both,
    };
    using Wanted = std::function<bool(const std::string &name)>;

    Disk() = default;
    virtual ~Disk() = default;
    Disk(const Disk &) = delete;
    Disk &operator=(const Disk &) = delete;

    virtual DosError Find(const std::string &path, FileInfo &info) = 0;
    virtual bool Exists(const std::string &path);
    // Those in a folder whose name is wanted, without . and .., in the order they are shown
    virtual DosError List(const std::string &folder, const Wanted &wanted, std::vector<FileInfo> &found) = 0;
    virtual DosError Open(const std::string &path, Access access, std::shared_ptr<DiskFile> &file) = 0;
    virtual std::string Label() const = 0; // up to 11 letters, or none
    virtual unsigned LabelAttributes() const { return VolumeLabel; }
    virtual DiskShape Shape() const = 0;
    virtual uint64_t FreeBytes() const { return 0; }
    // Where the host has it; or, with FileNotFound, would have it
    virtual DosError Locate(const std::string &path, std::filesystem::path &host) = 0;
    // As it is: only images have sectors.
    virtual bool ReadSectors(uint32_t first, uint32_t count, uint8_t *at) const;
    virtual bool WriteSectors(uint32_t first, uint32_t count, const uint8_t *at);
    // Nobody can write to it, as to a floppy whose tab is closed.
    virtual bool IsProtected() const { return true; }
    // Not a CD that has only sound
    virtual bool HasFiles() const { return true; }
    // If it is a CD, and one sector of sound. Any other disk is like a CD without music.
    virtual std::vector<CdTrack> Tracks() const;
    virtual bool ReadSound(uint32_t sector, uint8_t *at) const;

    // Folders, and the images of floppies, can be written.
    virtual DosError Create(const std::string &path, unsigned attributes, bool only_new, std::shared_ptr<DiskFile> &file);
    virtual DosError WriteLater(const std::string &path, const std::string &text);
    virtual void EndWriting() {}
    virtual DosError SetAttributes(const std::string &path, unsigned attributes);
    virtual DosError Remove(const std::string &path);
    virtual DosError Rename(const std::string &from, const std::string &to);
    virtual DosError MakeDirectory(const std::string &path);
    virtual DosError RemoveDirectory(const std::string &path);
    // Another name for the label that it has, as 11 characters; with none, the label goes.
    virtual DosError Relabel(const std::string &name);
};

// What the images of floppies and CDs have in common
class ImageDisk : public Disk
{
  public:
    explicit ImageDisk(std::filesystem::path image) : place(std::move(image)) {}
    DosError Find(const std::string &path, FileInfo &info) override;
    DosError List(const std::string &folder, const Wanted &wanted, std::vector<FileInfo> &found) override;
    DosError Open(const std::string &path, Access access, std::shared_ptr<DiskFile> &file) override;
    DosError Locate(const std::string &path, std::filesystem::path &host) override;

  protected:
    // With its place in the image: the first cluster of a floppy's, the first sector of a CD's
    struct Entry : FileInfo
    {
        uint32_t first = 0;
        size_t place = 0; // of a floppy's entry itself
    };
    virtual Entry Root() const = 0;
    virtual std::vector<Entry> Entries(const Entry &folder) const = 0;
    DosError Walk(const std::string &path, Entry &entry) const;

  private:
    virtual ImageFile::Copy CopyOf(const Entry &file) const = 0;
    const std::filesystem::path place;
};

std::string UpperCase(std::string_view text);
// "verylongname.extension" -> "VERYLONG.EXT". False if DOS cannot have such a name.
bool ShortName(std::string_view part, std::string &result);
// "WINDOWS\X.TXT" -> {"WINDOWS", "X.TXT"}
std::vector<std::string> PathParts(std::string_view path);
DosError ErrorOfHost(); // errno's

} // namespace neo3x
