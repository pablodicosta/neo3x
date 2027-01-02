// SPDX-License-Identifier: GPL-2.0-or-later
#include "dos/disk.h"
#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <utility>
#include <vector>
#include "cpu/bytes.h"

namespace neo3x
{

namespace
{

constexpr size_t NameLength = 8, ExtensionLength = 3;

bool ValidInName(char c) { return uint8_t(c) > ' ' && std::string_view("\"/\\[]:|<>+=;,").find(c) == std::string_view::npos; }

} // namespace

std::string UpperCase(std::string_view text)
{
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(), [](char c) { return c >= 'a' && c <= 'z' ? char(c - 32) : c; });
    return result;
}

bool ShortName(std::string_view part, std::string &result)
{
    const size_t dot = part.find('.');
    const std::string_view name = part.substr(0, std::min(dot, NameLength));
    std::string_view extension = dot == std::string_view::npos ? std::string_view() : part.substr(dot + 1);
    extension = extension.substr(0, std::min(extension.find('.'), ExtensionLength));
    result = UpperCase(name);
    if (!extension.empty())
        result += '.' + UpperCase(extension);
    return !name.empty() && std::all_of(result.begin(), result.end(), ValidInName);
}

std::vector<std::string> PathParts(std::string_view path)
{
    std::vector<std::string> parts;
    for (size_t at = 0; at < path.size();)
    {
        const size_t end = std::min(path.find('\\', at), path.size());
        parts.emplace_back(path.substr(at, end - at));
        at = end + 1;
    }
    return parts;
}

DosError ErrorOfHost()
{
    switch (errno)
    {
    case ENOENT:
        return FileNotFound;
    case ENOTDIR:
        return PathNotFound;
    case EMFILE:
    case ENFILE:
        return TooManyFiles;
    case EEXIST:
        return FileExists;
    default:
        return AccessDenied;
    }
}

DosTime DosTime::From(std::time_t seconds)
{
    std::tm t = {};
    localtime_r(&seconds, &t);
    if (t.tm_year < 80)
        return {0, 0x21}; // DOS begins on 1980-01-01
    return {uint16_t(t.tm_hour << 11 | t.tm_min << 5 | t.tm_sec / 2),
            uint16_t((t.tm_year - 80) << 9 | (t.tm_mon + 1) << 5 | t.tm_mday)};
}

std::time_t DosTime::Seconds() const
{
    std::tm t = {};
    t.tm_year = (date >> 9) + 80;
    t.tm_mon = ((date >> 5) & 15) - 1;
    t.tm_mday = date & 31;
    t.tm_hour = time >> 11;
    t.tm_min = (time >> 5) & 63;
    t.tm_sec = (time & 31) * 2;
    t.tm_isdst = -1;
    return std::mktime(&t);
}

HostFile::~HostFile() { close(descriptor); }
ssize_t HostFile::Read(uint8_t *at, size_t size) { return read(descriptor, at, size); }
ssize_t HostFile::Write(const uint8_t *at, size_t size) { return write(descriptor, at, size); }
int64_t HostFile::Seek(int64_t distance, int origin) { return lseek(descriptor, distance, origin); }
bool HostFile::EndHere() { return !ftruncate(descriptor, lseek(descriptor, 0, SEEK_CUR)); }

DosTime HostFile::Time() const
{
    struct stat status = {};
    fstat(descriptor, &status);
    return DosTime::From(status.st_mtime);
}

bool HostFile::SetTime(std::time_t seconds)
{
    const timespec times[] = {{seconds, 0}, {seconds, 0}};
    return !futimens(descriptor, times);
}

ssize_t ImageFile::Read(uint8_t *at, size_t size)
{
    size = size_t(std::clamp<int64_t>(int64_t(info.size) - place, 0, int64_t(size)));
    if (size && !copy(uint32_t(place), at, size))
        return -1;
    place += int64_t(size);
    return ssize_t(size);
}

int64_t ImageFile::Seek(int64_t distance, int origin)
{
    const int64_t wanted = distance + (origin == SEEK_SET ? 0 : origin == SEEK_CUR ? place : int64_t(info.size));
    if (wanted < 0)
        return -1;
    return place = wanted;
}

bool Disk::Exists(const std::string &path)
{
    FileInfo info;
    return Find(path, info) == NoError;
}

bool Disk::ReadSectors(uint32_t, uint32_t, uint8_t *) const { return false; }
bool Disk::WriteSectors(uint32_t, uint32_t, const uint8_t *) { return false; }
bool Disk::ReadSound(uint32_t, uint8_t *) const { return false; }

std::vector<CdTrack> Disk::Tracks() const
{
    constexpr uint32_t Usual = 74 * 60 * CdTrack::SectorsInSecond; // a CD has 74 minutes
    return {{1, false, 0, Usual}};
}

DosError Disk::Create(const std::string &, unsigned, bool, std::shared_ptr<DiskFile> &) { return WriteProtected; }
DosError Disk::WriteLater(const std::string &, const std::string &) { return WriteProtected; }
DosError Disk::SetAttributes(const std::string &, unsigned) { return WriteProtected; }
DosError Disk::Remove(const std::string &) { return WriteProtected; }
DosError Disk::Rename(const std::string &, const std::string &) { return WriteProtected; }
DosError Disk::MakeDirectory(const std::string &) { return WriteProtected; }
DosError Disk::RemoveDirectory(const std::string &) { return WriteProtected; }
DosError Disk::Relabel(const std::string &) { return IsProtected() ? WriteProtected : AccessDenied; }

DiskShape DiskShape::From(const uint8_t *parameters)
{
    DiskShape shape;
    shape.sector_size = Load16(parameters);
    shape.cluster_sectors = parameters[2];
    shape.reserved = Load16(parameters + 3);
    shape.fats = parameters[5];
    shape.root_entries = Load16(parameters + 6);
    shape.sectors = Load16(parameters + 8);
    shape.medium = parameters[10];
    shape.fat_sectors = Load16(parameters + 11);
    shape.track_sectors = Load16(parameters + 13);
    shape.heads = Load16(parameters + 15);
    return shape;
}

void DiskShape::StoreTo(uint8_t *parameters) const
{
    Store16(parameters, uint16_t(sector_size));
    parameters[2] = uint8_t(cluster_sectors);
    Store16(parameters + 3, uint16_t(reserved));
    parameters[5] = uint8_t(fats);
    Store16(parameters + 6, uint16_t(root_entries));
    Store16(parameters + 8, uint16_t(sectors < 0x10000 ? sectors : 0));
    parameters[10] = medium;
    Store16(parameters + 11, uint16_t(fat_sectors));
    Store16(parameters + 13, uint16_t(track_sectors));
    Store16(parameters + 15, uint16_t(heads));
}

DosError ImageDisk::Walk(const std::string &path, Entry &entry) const
{
    entry = Root();
    const std::vector<std::string> parts = PathParts(path);
    for (size_t i = 0; i < parts.size(); ++i)
    {
        if (!(entry.attributes & Directory))
            return PathNotFound;
        const std::vector<Entry> entries = Entries(entry);
        const auto found = std::find_if(entries.begin(), entries.end(), [&](const Entry &one) { return one.name == parts[i]; });
        if (found == entries.end())
            return i + 1 == parts.size() ? FileNotFound : PathNotFound;
        entry = *found;
    }
    return NoError;
}

DosError ImageDisk::Find(const std::string &path, FileInfo &info)
{
    Entry entry;
    const DosError error = Walk(path, entry);
    info = std::move(entry);
    return error;
}

DosError ImageDisk::List(const std::string &folder, const Wanted &wanted, std::vector<FileInfo> &found)
{
    Entry entry;
    if (Walk(folder, entry) || !(entry.attributes & Directory))
        return PathNotFound;
    for (const Entry &one : Entries(entry))
        if (wanted(one.name))
            found.push_back(one);
    return NoError;
}

DosError ImageDisk::Open(const std::string &path, Access, std::shared_ptr<DiskFile> &file)
{
    Entry entry;
    if (const DosError error = Walk(path, entry))
        return error;
    if (entry.attributes & Directory)
        return AccessDenied;
    file = std::make_shared<ImageFile>(entry, CopyOf(entry));
    return NoError;
}

// Not a file of the host: the image, and behind it the path in it
DosError ImageDisk::Locate(const std::string &path, std::filesystem::path &host)
{
    Entry entry;
    host = place;
    for (const std::string &part : PathParts(path))
        host /= part;
    return Walk(path, entry);
}

} // namespace neo3x
