// SPDX-License-Identifier: GPL-2.0-or-later
#include "dos/files.h"
#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <sys/xattr.h>
#include <system_error>
#include <unistd.h>
#include <utility>
#include <vector>

namespace neo3x
{

namespace fs = std::filesystem;

namespace
{

constexpr std::string_view Label = "NEO3X"; // of drive C:
constexpr size_t NameLength = 8, ExtensionLength = 3;
// Samba and Wine keep the attributes that Linux has no place for here too.
constexpr const char *AttributeName = "user.DOSATTRIB";
constexpr unsigned KeptAttributes = Hidden | System | Archive;

char Upper(char c) { return c >= 'a' && c <= 'z' ? char(c - 32) : c; }

std::string Upper(std::string_view text)
{
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(), [](char c) { return Upper(c); });
    return result;
}

bool ValidInName(char c) { return uint8_t(c) > ' ' && std::string_view("\"/\\[]:|<>+=;,").find(c) == std::string_view::npos; }

// "verylongname.extension" -> "VERYLONG.EXT"
bool ShortName(std::string_view part, std::string &result)
{
    const size_t dot = part.find('.');
    const std::string_view name = part.substr(0, std::min(dot, NameLength));
    std::string_view extension = dot == std::string_view::npos ? std::string_view() : part.substr(dot + 1);
    extension = extension.substr(0, std::min(extension.find('.'), ExtensionLength));
    result = Upper(name);
    if (!extension.empty())
        result += '.' + Upper(extension);
    return !name.empty() && std::all_of(result.begin(), result.end(), ValidInName);
}

// Whether a host name can be shown to DOS as it is.
bool IsShortName(const std::string &name)
{
    std::string shortened;
    return ShortName(name, shortened) && shortened == Upper(name);
}

// "C:\WINDOWS\X.TXT" -> {"WINDOWS", "X.TXT"}
std::vector<std::string> Parts(std::string_view full)
{
    std::vector<std::string> parts;
    for (size_t at = 3; at < full.size();)
    {
        const size_t end = std::min(full.find('\\', at), full.size());
        parts.emplace_back(full.substr(at, end - at));
        at = end + 1;
    }
    return parts;
}

DosError FromErrno()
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

DosError Result(int failed) { return failed ? FromErrno() : NoError; }

unsigned AttributesOf(const fs::path &host, const struct stat &status)
{
    unsigned attributes = status.st_mode & S_IWUSR ? 0u : unsigned(ReadOnly);
    char text[16];
    const ssize_t length = getxattr(host.c_str(), AttributeName, text, sizeof text);
    unsigned kept = S_ISDIR(status.st_mode) ? 0u : unsigned(Archive);
    if (length > 2 && text[0] == '0' && text[1] == 'x')
        std::from_chars(text + 2, text + length, kept, 16);
    return attributes | (kept & KeptAttributes) | (S_ISDIR(status.st_mode) ? unsigned(Directory) : 0);
}

// DOS compares names as 8 + 3 characters, with * filling up with ?.
std::string Expanded(std::string_view name)
{
    std::string result;
    const size_t dot = name.find('.');
    const auto part = [&](std::string_view text, size_t length) {
        for (size_t i = 0; i < length; ++i)
        {
            const bool star = text.find('*') <= i;
            result += star ? '?' : i < text.size() ? text[i] : ' ';
        }
    };
    part(name.substr(0, dot), NameLength);
    part(dot == std::string_view::npos ? std::string_view() : name.substr(dot + 1), ExtensionLength);
    return result;
}

bool Matches(const std::string &expanded_pattern, std::string_view name)
{
    const std::string expanded = Expanded(name);
    return std::equal(expanded.begin(), expanded.end(), expanded_pattern.begin(),
                      [](char c, char p) { return p == '?' || c == p; });
}

} // namespace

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

DosError Files::FullPath(const Place &place, std::string_view name, std::string &full)
{
    unsigned drive = place.drive;
    if (name.size() >= 2 && name[1] == ':')
    {
        drive = unsigned(Upper(name[0]) - 'A');
        name.remove_prefix(2);
    }
    if (drive >= 26)
        return PathNotFound;
    std::string path(1, char('A' + drive));
    path += ":\\";
    std::vector<std::string> parts;
    const bool absolute = !name.empty() && (name[0] == '\\' || name[0] == '/');
    if (!absolute && drive == DriveC)
        parts = Parts(path + place.directory);
    if (name.empty())
        return FileNotFound;
    for (size_t at = 0; at < name.size();)
    {
        const size_t end = std::min(name.find_first_of("\\/", at), name.size());
        const std::string_view part = name.substr(at, end - at);
        at = end + 1;
        if (part.empty() || part == ".")
            continue;
        if (part == "..")
        {
            if (parts.empty())
                return PathNotFound;
            parts.pop_back();
            continue;
        }
        std::string shortened;
        if (!ShortName(part, shortened))
            return end < name.size() ? PathNotFound : FileNotFound;
        parts.push_back(std::move(shortened));
    }
    for (size_t i = 0; i < parts.size(); ++i)
        path += (i ? "\\" : "") + parts[i];
    full = std::move(path);
    return NoError;
}

DosError Files::Locate(const std::string &full, fs::path &host) const
{
    const DosError error = Find(full, host);
    if (!error)
        writer.Await(host);
    return error;
}

bool Files::Exists(const std::string &full) const
{
    fs::path host;
    return Find(full, host) == NoError;
}

DosError Files::Find(const std::string &full, fs::path &host) const
{
    if (full.size() < 3 || full[0] != 'C')
        return PathNotFound;
    host = root;
    const std::vector<std::string> parts = Parts(full);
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
                return Upper(entry.path().filename().native()) == parts[i];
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

bool Files::IsDirectory(const std::string &full) const
{
    unsigned attributes;
    return Attributes(full, attributes) == NoError && attributes & Directory;
}

std::vector<uint8_t> Files::Contents(const std::string &full) const
{
    std::filesystem::path host;
    if (Locate(full, host))
        return {};
    std::ifstream stream(host, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(stream), {});
}

DosError Files::Attributes(const std::string &full, unsigned &attributes) const
{
    fs::path host;
    if (const DosError error = Locate(full, host))
        return error;
    struct stat status;
    if (stat(host.c_str(), &status))
        return FromErrno();
    attributes = AttributesOf(host, status);
    return NoError;
}

DosError Files::SetAttributes(const std::string &full, unsigned attributes) const
{
    fs::path host;
    if (const DosError error = Locate(full, host))
        return error;
    struct stat status;
    if (stat(host.c_str(), &status))
        return FromErrno();
    if (attributes & (VolumeLabel | Directory))
        return AccessDenied;
    // The extended attribute first: a file that is read-only refuses it.
    const mode_t writable = status.st_mode | S_IWUSR;
    if (chmod(host.c_str(), writable))
        return FromErrno();
    char text[8];
    const int length = std::snprintf(text, sizeof text, "0x%x", attributes & KeptAttributes);
    if (attributes & (Hidden | System) || !(attributes & Archive))
        setxattr(host.c_str(), AttributeName, text, size_t(length), 0); // some file systems have none
    else
        removexattr(host.c_str(), AttributeName);
    if (attributes & ReadOnly)
        return Result(chmod(host.c_str(), status.st_mode & ~mode_t(S_IWUSR | S_IWGRP | S_IWOTH)));
    return NoError;
}

DosError Files::Open(const std::string &full, int flags, int &descriptor) const
{
    fs::path host;
    if (const DosError error = Locate(full, host))
        return error;
    if (IsDirectory(full))
        return AccessDenied;
    descriptor = open(host.c_str(), flags | O_CLOEXEC);
    return Result(descriptor < 0);
}

DosError Files::Create(const std::string &full, unsigned attributes, bool only_new, int &descriptor) const
{
    fs::path host;
    const DosError error = Locate(full, host);
    if (error && error != FileNotFound)
        return error;
    if (!error && only_new)
        return FileExists;
    if (!error && IsDirectory(full))
        return AccessDenied;
    if (Parts(full).empty() || full.find_first_of("*?") != std::string::npos)
        return PathNotFound;
    descriptor = open(host.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC | (only_new ? O_EXCL : 0), 0666);
    if (descriptor < 0)
        return FromErrno();
    if (attributes & (ReadOnly | Hidden | System))
        return SetAttributes(full, (attributes & (ReadOnly | Hidden | System)) | Archive);
    return NoError;
}

DosError Files::WriteLater(const std::string &full, std::string text) const
{
    fs::path host;
    int descriptor = -1;
    const DosError error = Find(full, host);
    if (error == FileNotFound)
    {
        if (const DosError failed = Create(full, 0, false, descriptor))
            return failed;
    }
    else if (error || (descriptor = open(host.c_str(), O_WRONLY | O_CLOEXEC)) < 0)
        return error ? error : FromErrno();
    writer.Write(host, descriptor, std::move(text));
    return NoError;
}

DosError Files::Remove(const std::string &full) const
{
    unsigned attributes;
    fs::path host;
    if (const DosError error = Attributes(full, attributes))
        return error;
    if (attributes & (ReadOnly | Directory))
        return AccessDenied;
    Locate(full, host);
    return Result(unlink(host.c_str()));
}

DosError Files::Rename(const std::string &from, const std::string &to) const
{
    fs::path source, target;
    if (const DosError error = Locate(from, source))
        return error;
    const DosError error = Locate(to, target);
    if (!error)
        return AccessDenied;
    return error == FileNotFound ? Result(rename(source.c_str(), target.c_str())) : error;
}

DosError Files::MakeDirectory(const std::string &full) const
{
    fs::path host;
    const DosError error = Locate(full, host);
    if (!error)
        return AccessDenied;
    return error == FileNotFound ? Result(mkdir(host.c_str(), 0777)) : error;
}

DosError Files::RemoveDirectory(const std::string &full) const
{
    fs::path host;
    if (Locate(full, host) || !IsDirectory(full))
        return PathNotFound;
    return Parts(full).empty() ? AccessDenied : Result(rmdir(host.c_str()));
}

DosError Files::List(const std::string &pattern, unsigned attributes, std::vector<FileInfo> &found) const
{
    const size_t slash = pattern.rfind('\\');
    if (slash == std::string::npos || slash < 2)
        return PathNotFound;
    const std::string expanded = Expanded(std::string_view(pattern).substr(slash + 1));
    const std::string directory = pattern.substr(0, std::max<size_t>(slash, 3));
    fs::path host;
    if (Locate(directory, host) || !IsDirectory(directory))
        return PathNotFound;
    const bool is_root = directory.size() == 3;
    const auto add = [&](const std::string &name, const fs::path &file) {
        struct stat status;
        if (!Matches(expanded, name))
            return;
        writer.Await(file);
        if (stat(file.c_str(), &status))
            return;
        const unsigned has = AttributesOf(file, status);
        if ((has & (Hidden | System | Directory)) & ~attributes)
            return;
        found.push_back({name, has, DosTime::From(status.st_mtime), S_ISDIR(status.st_mode) ? 0 : uint32_t(status.st_size)});
    };
    if (attributes != VolumeLabel)
    {
        std::error_code error;
        for (const fs::directory_entry &entry : fs::directory_iterator(host, error))
            if (IsShortName(entry.path().filename().native()))
                add(Upper(entry.path().filename().native()), entry.path());
        std::sort(found.begin(), found.end(), [](const FileInfo &a, const FileInfo &b) { return a.name < b.name; });
        if (!is_root && attributes & Directory)
            for (const char *dots : {"..", "."})
            {
                struct stat status;
                if (expanded == Expanded("*.*") && !stat((host / dots).c_str(), &status))
                    found.insert(found.begin(), {dots, Directory, DosTime::From(status.st_mtime), 0});
            }
    }
    if (is_root && attributes & VolumeLabel && Matches(expanded, Label))
        found.insert(found.begin(), {std::string(Label), VolumeLabel, {}, 0});
    return found.empty() ? NoMoreFiles : NoError;
}

void Files::Space(uint64_t &total, uint64_t &free) const
{
    struct statvfs status = {};
    statvfs(root.c_str(), &status);
    total = uint64_t(status.f_blocks) * status.f_frsize;
    free = uint64_t(status.f_bavail) * status.f_frsize;
}

bool Files::IsDevice(std::string_view full)
{
    std::string_view name = full.substr(full.find_last_of("\\:") + 1);
    name = name.substr(0, name.find('.'));
    static constexpr std::string_view devices[] = {"NUL",  "CON",  "AUX",  "PRN",  "CLOCK$", "COM1", "COM2",
                                                   "COM3", "COM4", "LPT1", "LPT2", "LPT3"};
    return std::find(std::begin(devices), std::end(devices), name) != std::end(devices);
}

} // namespace neo3x
