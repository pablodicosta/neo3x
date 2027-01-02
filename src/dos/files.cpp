// SPDX-License-Identifier: GPL-2.0-or-later
#include "dos/files.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <sys/types.h>
#include <utility>
#include <vector>
#include "dos/disk.h"
#include "dos/host_folder.h"

namespace neo3x
{

namespace
{

constexpr size_t NameLength = 8, ExtensionLength = 3;
constexpr size_t RootLength = 3; // "C:\"

unsigned DriveOf(const std::string &full) { return unsigned(full[0] - 'A'); }
std::string PathOf(const std::string &full) { return full.substr(std::min(full.size(), RootLength)); }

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

Files::Files(const std::filesystem::path &folder)
{
    drives[DriveC].kind = Kind::HardDisk;
    drives[DriveC].disk = std::make_shared<HostFolder>(folder, "NEO3X");
}

void Files::AddDrive(unsigned drive, Kind kind)
{
    const std::lock_guard lock(mutex);
    if (drives[drive].kind == Kind::None)
        drives[drive].kind = kind;
}

Files::Kind Files::KindOf(unsigned drive) const
{
    const std::lock_guard lock(mutex);
    return drive < DriveCount ? drives[drive].kind : Kind::None;
}

void Files::Insert(unsigned drive, std::shared_ptr<Disk> disk)
{
    const std::lock_guard lock(mutex);
    drives[drive].changed = true;
    drives[drive].disk.swap(disk); // the old one goes when nobody uses it any more
}

bool Files::TakeChange(unsigned drive)
{
    const std::lock_guard lock(mutex);
    return std::exchange(drives[drive].changed, false);
}

DosError Files::DiskIn(unsigned drive, std::shared_ptr<Disk> &disk) const
{
    if (KindOf(drive) == Kind::None)
        return PathNotFound;
    const std::lock_guard lock(mutex);
    disk = drives[drive].disk;
    if (disk)
        return NoError;
    failed_drive = drive;
    return NotReady;
}

DosError Files::DiskOf(const std::string &full, std::shared_ptr<Disk> &disk) const
{
    if (full.size() < RootLength)
        return PathNotFound;
    const DosError error = DiskIn(DriveOf(full), disk);
    if (error || disk->HasFiles())
        return error;
    failed_drive = DriveOf(full);
    return NotReady;
}

// MSCDEX refuses at once, as for a file of a network; the user cannot help there.
DosError Files::Protected(unsigned drive) const
{
    failed_drive = drive;
    return KindOf(drive) == Kind::CdRom ? AccessDenied : WriteProtected;
}

template <typename Change> DosError Files::Write(const std::string &full, Change change) const
{
    std::shared_ptr<Disk> disk;
    if (const DosError error = DiskOf(full, disk))
        return error;
    const DosError error = change(*disk, PathOf(full));
    return error == WriteProtected ? Protected(DriveOf(full)) : error;
}

DosError Files::FullPath(const Place &place, std::string_view name, std::string &full)
{
    unsigned drive = place.drive;
    if (name.size() >= 2 && name[1] == ':')
    {
        drive = unsigned(UpperCase(name.substr(0, 1))[0] - 'A');
        name.remove_prefix(2);
    }
    if (drive >= DriveCount)
        return PathNotFound;
    std::string path(1, char('A' + drive));
    path += ":\\";
    std::vector<std::string> parts;
    const bool absolute = !name.empty() && (name[0] == '\\' || name[0] == '/');
    if (!absolute && drive == place.drive)
        parts = PathParts(place.directory);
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

DosError Files::Locate(const std::string &full, std::filesystem::path &host) const
{
    std::shared_ptr<Disk> disk;
    if (const DosError error = DiskOf(full, disk))
        return error;
    return disk->Locate(PathOf(full), host);
}

bool Files::Exists(const std::string &full) const
{
    std::shared_ptr<Disk> disk;
    return !DiskOf(full, disk) && disk->Exists(PathOf(full));
}

bool Files::IsDirectory(const std::string &full) const
{
    unsigned attributes;
    return Attributes(full, attributes) == NoError && attributes & Directory;
}

std::vector<uint8_t> Files::Contents(const std::string &full) const
{
    std::shared_ptr<DiskFile> file;
    if (Open(full, Disk::Access::Read, file))
        return {};
    std::vector<uint8_t> contents(size_t(std::max<int64_t>(file->Seek(0, SEEK_END), 0)));
    file->Seek(0, SEEK_SET);
    const ssize_t read = file->Read(contents.data(), contents.size());
    contents.resize(size_t(std::max<ssize_t>(read, 0)));
    return contents;
}

DosError Files::Attributes(const std::string &full, unsigned &attributes) const
{
    std::shared_ptr<Disk> disk;
    if (const DosError error = DiskOf(full, disk))
        return error;
    FileInfo info;
    const DosError error = disk->Find(PathOf(full), info);
    attributes = info.attributes;
    return error;
}

DosError Files::Open(const std::string &full, Disk::Access access, std::shared_ptr<DiskFile> &file) const
{
    std::shared_ptr<Disk> disk;
    if (const DosError error = DiskOf(full, disk))
        return error;
    const bool on_cd = KindOf(DriveOf(full)) == Kind::CdRom;
    // MSCDEX lets a program open a file for both, but not only for writing.
    if (access == Disk::Access::Write && on_cd)
        return AccessDenied;
    const DosError error = disk->Open(PathOf(full), access, file);
    return error == PathNotFound && on_cd ? FileNotFound : error; // and it has one error for both
}

DosError Files::Create(const std::string &full, unsigned attributes, bool only_new, std::shared_ptr<DiskFile> &file) const
{
    return Write(full, [&](Disk &disk, const std::string &path) { return disk.Create(path, attributes, only_new, file); });
}

DosError Files::WriteLater(const std::string &full, const std::string &text) const
{
    return Write(full, [&](Disk &disk, const std::string &path) { return disk.WriteLater(path, text); });
}

void Files::EndWriting() const
{
    for (unsigned drive = 0; drive < DriveCount; ++drive)
        if (std::shared_ptr<Disk> disk; KindOf(drive) != Kind::None && !DiskIn(drive, disk))
            disk->EndWriting();
}

DosError Files::SetAttributes(const std::string &full, unsigned attributes) const
{
    return Write(full, [&](Disk &disk, const std::string &path) { return disk.SetAttributes(path, attributes); });
}

DosError Files::Remove(const std::string &full) const
{
    return Write(full, [](Disk &disk, const std::string &path) { return disk.Remove(path); });
}

DosError Files::Rename(const std::string &from, const std::string &to) const
{
    if (from[0] != to[0])
        return NotSameDrive;
    return Write(from, [&](Disk &disk, const std::string &path) { return disk.Rename(path, PathOf(to)); });
}

DosError Files::MakeDirectory(const std::string &full) const
{
    return Write(full, [](Disk &disk, const std::string &path) { return disk.MakeDirectory(path); });
}

DosError Files::RemoveDirectory(const std::string &full) const
{
    return Write(full, [](Disk &disk, const std::string &path) { return disk.RemoveDirectory(path); });
}

DosError Files::List(const std::string &pattern, unsigned attributes, std::vector<FileInfo> &found) const
{
    const size_t slash = pattern.rfind('\\');
    if (slash == std::string::npos || slash < RootLength - 1)
        return PathNotFound;
    std::shared_ptr<Disk> disk;
    if (const DosError error = DiskOf(pattern, disk))
        return error;
    const std::string wanted = Expanded(std::string_view(pattern).substr(slash + 1));
    const std::string folder = slash < RootLength ? "" : pattern.substr(RootLength, slash - RootLength);
    FileInfo own;
    if (disk->Find(folder, own) || !(own.attributes & Directory))
        return PathNotFound;
    const bool on_cd = KindOf(DriveOf(pattern)) == Kind::CdRom;
    if (attributes != VolumeLabel)
    {
        std::vector<FileInfo> all;
        disk->List(folder, [&](const std::string &name) { return Matches(wanted, name); }, all);
        for (FileInfo &one : all)
            if (!(one.attributes & (Hidden | System | Directory) & ~attributes))
                found.push_back(std::move(one));
        if (!folder.empty() && attributes & Directory && wanted == Expanded("*.*"))
        {
            FileInfo parent;
            disk->Find(folder.substr(0, folder.rfind('\\') == std::string::npos ? 0 : folder.rfind('\\')), parent);
            found.insert(found.begin(), {{".", Directory, own.time, own.size}, {"..", Directory, parent.time, parent.size}});
        }
    }
    // On a CD it is no part of the folder.
    std::string label = disk->Label();
    if (label.size() > NameLength)
        label = label.substr(0, label.find_last_not_of(' ', NameLength - 1) + 1) + "." + label.substr(NameLength);
    if (folder.empty() && !label.empty() && (on_cd ? attributes == VolumeLabel : (attributes & VolumeLabel) != 0) && Matches(wanted, label))
        found.insert(found.begin(), {label, disk->LabelAttributes() | (on_cd ? unsigned(ReadOnly) : 0U), {}, 0});
    return found.empty() ? NoMoreFiles : NoError;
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
