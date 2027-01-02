// SPDX-License-Identifier: GPL-2.0-or-later
#include "dos/host_folder.h"
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <sys/xattr.h>
#include <system_error>
#include <unistd.h>
#include <utility>
#include <vector>
#include "dos/disk.h"

namespace neo3x
{

namespace fs = std::filesystem;

namespace
{

// Samba and Wine keep the attributes that Linux has no place for here too.
constexpr const char *AttributeName = "user.DOSATTRIB";
constexpr unsigned KeptAttributes = Hidden | System | Archive;

// Whether a host name can be shown to DOS as it is.
bool IsShortName(const std::string &name)
{
    std::string shortened;
    return ShortName(name, shortened) && shortened == UpperCase(name);
}

DosError Result(int failed) { return failed ? ErrorOfHost() : NoError; }

unsigned AttributesOf(const fs::path &host, const struct stat &status)
{
    const bool is_folder = S_ISDIR(status.st_mode);
    char text[16];
    const ssize_t length = getxattr(host.c_str(), AttributeName, text, sizeof text);
    unsigned kept = is_folder ? 0u : unsigned(Archive);
    if (length > 2 && text[0] == '0' && text[1] == 'x')
        std::from_chars(text + 2, text + length, kept, 16);
    // DOS lets everybody write into a folder that is read-only, so that is only a mark.
    if (is_folder)
        return (kept & (KeptAttributes | ReadOnly)) | Directory;
    return (status.st_mode & S_IWUSR ? 0u : unsigned(ReadOnly)) | (kept & KeptAttributes);
}

bool Describe(const fs::path &host, FileInfo &info)
{
    struct stat status;
    if (stat(host.c_str(), &status))
        return false;
    info.attributes = AttributesOf(host, status);
    info.time = DosTime::From(status.st_mtime);
    info.size = S_ISDIR(status.st_mode) ? 0 : uint32_t(status.st_size);
    return true;
}

} // namespace

DosError HostFolder::Locate(const std::string &path, fs::path &host)
{
    const DosError error = Look(path, host);
    if (!error)
        writer.Await(host);
    return error;
}

DosError HostFolder::Look(const std::string &path, fs::path &host) const
{
    host = root;
    const std::vector<std::string> parts = PathParts(path);
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const bool last = i + 1 == parts.size();
        struct stat status;
        if (stat((host / parts[i]).c_str(), &status) != 0)
        {
            // Another spelling of the same name
            std::error_code error;
            const fs::directory_iterator entries(host, error), end;
            const auto same = std::find_if(entries, end, [&](const fs::directory_entry &entry) {
                return UpperCase(entry.path().filename().native()) == parts[i];
            });
            if (same == end)
            {
                host /= parts[i];
                return last ? FileNotFound : PathNotFound;
            }
            host = same->path();
            if (stat(host.c_str(), &status) != 0)
                return AccessDenied;
        }
        else
            host /= parts[i];
        if (!last && !S_ISDIR(status.st_mode))
            return PathNotFound;
    }
    return NoError;
}

bool HostFolder::Exists(const std::string &path)
{
    fs::path host;
    return Look(path, host) == NoError;
}

DosError HostFolder::Find(const std::string &path, FileInfo &info)
{
    fs::path host;
    if (const DosError error = Locate(path, host))
        return error;
    info.name = path.substr(path.rfind('\\') + 1);
    return Describe(host, info) ? NoError : ErrorOfHost();
}

DosError HostFolder::List(const std::string &folder, const Wanted &wanted, std::vector<FileInfo> &found)
{
    fs::path host;
    if (Locate(folder, host) || !fs::is_directory(host))
        return PathNotFound;
    std::error_code error;
    for (const fs::directory_entry &entry : fs::directory_iterator(host, error))
    {
        FileInfo info;
        const std::string name = entry.path().filename().native();
        info.name = UpperCase(name);
        if (!IsShortName(name) || !wanted(info.name))
            continue;
        writer.Await(entry.path());
        if (Describe(entry.path(), info))
            found.push_back(std::move(info));
    }
    std::sort(found.begin(), found.end(), [](const FileInfo &a, const FileInfo &b) { return a.name < b.name; });
    return NoError;
}

DosError HostFolder::Open(const std::string &path, Access access, std::shared_ptr<DiskFile> &file)
{
    fs::path host;
    if (const DosError error = Locate(path, host))
        return error;
    if (fs::is_directory(host))
        return AccessDenied;
    // A program may open a file of a protected disk for writing, but not write to it.
    const int flags = access == Access::Read || is_protected ? O_RDONLY : access == Access::Write ? O_WRONLY : O_RDWR;
    const int descriptor = open(host.c_str(), flags | O_CLOEXEC);
    if (descriptor < 0)
        return ErrorOfHost();
    file = std::make_shared<HostFile>(descriptor, is_protected);
    return NoError;
}

DiskShape HostFolder::Shape() const
{
    // FAT16, with clusters as large as that has at most
    DiskShape shape;
    shape.cluster_sectors = 32;
    shape.root_entries = 512;
    shape.fat_sectors = 256;
    shape.track_sectors = 63;
    shape.heads = 16;
    shape.medium = 0xf8;
    constexpr uint64_t MostClusters = 0xfff0;
    struct statvfs status = {};
    statvfs(root.c_str(), &status);
    shape.sectors = uint32_t(std::min(uint64_t(status.f_blocks) * status.f_frsize / shape.sector_size, MostClusters * shape.cluster_sectors));
    return shape;
}

uint64_t HostFolder::FreeBytes() const
{
    struct statvfs status = {};
    if (!is_protected)
        statvfs(root.c_str(), &status);
    return uint64_t(status.f_bavail) * status.f_frsize;
}

DosError HostFolder::SetAttributes(const std::string &path, unsigned attributes)
{
    if (is_protected)
        return WriteProtected;
    fs::path host;
    if (const DosError error = Locate(path, host))
        return error;
    struct stat status;
    if (stat(host.c_str(), &status))
        return ErrorOfHost();
    if (attributes & (VolumeLabel | Directory))
        return AccessDenied;
    // The extended attribute first: a file that is read-only refuses it.
    const mode_t writable = status.st_mode | S_IWUSR;
    if (chmod(host.c_str(), writable))
        return ErrorOfHost();
    const bool is_folder = S_ISDIR(status.st_mode);
    char text[8];
    const unsigned kept = attributes & (is_folder ? KeptAttributes | ReadOnly : KeptAttributes), usual = is_folder ? 0u : unsigned(Archive);
    const int length = std::snprintf(text, sizeof text, "0x%x", kept);
    if (kept != usual)
        setxattr(host.c_str(), AttributeName, text, size_t(length), 0); // some file systems have none
    else
        removexattr(host.c_str(), AttributeName);
    if (attributes & ReadOnly && !is_folder)
        return Result(chmod(host.c_str(), status.st_mode & ~mode_t(S_IWUSR | S_IWGRP | S_IWOTH)));
    return NoError;
}

DosError HostFolder::Create(const std::string &path, unsigned attributes, bool only_new, std::shared_ptr<DiskFile> &file)
{
    if (is_protected)
        return WriteProtected;
    fs::path host;
    const DosError error = Locate(path, host);
    if (error && error != FileNotFound)
        return error;
    if (!error && only_new)
        return FileExists;
    if (!error && fs::is_directory(host))
        return AccessDenied;
    if (path.empty() || path.find_first_of("*?") != std::string::npos)
        return FileNotFound;
    if (attributes & VolumeLabel) // it has one
        return AccessDenied;
    const int descriptor = open(host.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC | (only_new ? O_EXCL : 0), 0666);
    if (descriptor < 0)
        return ErrorOfHost();
    file = std::make_shared<HostFile>(descriptor, false);
    if (attributes & (ReadOnly | Hidden | System))
        return SetAttributes(path, (attributes & (ReadOnly | Hidden | System)) | Archive);
    return NoError;
}

DosError HostFolder::WriteLater(const std::string &path, const std::string &text)
{
    if (is_protected)
        return WriteProtected;
    fs::path host;
    if (const DosError error = Look(path, host); error == FileNotFound)
    {
        std::shared_ptr<DiskFile> made;
        if (const DosError failed = Create(path, 0, false, made))
            return failed;
    }
    else if (error)
        return error;
    const int descriptor = open(host.c_str(), O_WRONLY | O_CLOEXEC);
    if (descriptor < 0)
        return ErrorOfHost();
    writer.Write(host, descriptor, text);
    return NoError;
}

DosError HostFolder::Remove(const std::string &path)
{
    if (is_protected)
        return WriteProtected;
    fs::path host;
    FileInfo info;
    if (const DosError error = Locate(path, host))
        return error;
    if (!Describe(host, info))
        return ErrorOfHost();
    if (info.attributes & Directory)
        return FileNotFound;
    return info.attributes & ReadOnly ? AccessDenied : Result(unlink(host.c_str()));
}

DosError HostFolder::Rename(const std::string &from, const std::string &to)
{
    if (is_protected)
        return WriteProtected;
    fs::path source, target;
    if (const DosError error = Locate(from, source))
        return error;
    const DosError error = Locate(to, target);
    if (!error || (fs::is_directory(source) && source.parent_path() != target.parent_path())) // folders only get another name
        return AccessDenied;
    return error == FileNotFound ? Result(rename(source.c_str(), target.c_str())) : error;
}

DosError HostFolder::MakeDirectory(const std::string &path)
{
    if (is_protected)
        return WriteProtected;
    fs::path host;
    const DosError error = Locate(path, host);
    if (!error)
        return AccessDenied;
    return error == FileNotFound ? Result(mkdir(host.c_str(), 0777)) : error;
}

DosError HostFolder::RemoveDirectory(const std::string &path)
{
    if (is_protected)
        return WriteProtected;
    fs::path host;
    if (Locate(path, host))
        return PathNotFound;
    return path.empty() || !fs::is_directory(host) ? AccessDenied : Result(rmdir(host.c_str()));
}

} // namespace neo3x
