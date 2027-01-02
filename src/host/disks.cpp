// SPDX-License-Identifier: GPL-2.0-or-later
#include "host/disks.h"
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <unistd.h>
#include <utility>
#include <vector>
#include "dos/cd_image.h"
#include "dos/disk.h"
#include "dos/files.h"
#include "dos/floppy_image.h"
#include "dos/host_folder.h"

namespace neo3x
{

namespace fs = std::filesystem;

namespace
{

bool HasEnding(const fs::path &file, std::initializer_list<const char *> endings)
{
    const std::string ending = UpperCase(file.extension().native());
    return std::any_of(endings.begin(), endings.end(), [&](const char *one) { return ending == one; });
}

bool LooksLikeFloppy(const fs::path &file)
{
    std::error_code error;
    return fs::is_regular_file(file, error) && HasEnding(file, {".IMG", ".IMA", ".DSK", ".FLP", ".VFD"}) && FloppyImage::HasSizeOfOne(file);
}

// Numbers in names count as numbers: disk 10 comes after disk 9.
bool ComesBefore(const fs::path &first, const fs::path &second)
{
    const std::string a = UpperCase(first.filename().native()), b = UpperCase(second.filename().native());
    const auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size())
    {
        if (is_digit(a[i]) && is_digit(b[j]))
        {
            const auto number = [&](const std::string &text, size_t &at) {
                at = std::min(text.find_first_not_of('0', at), text.size());
                const size_t end = std::min(text.find_first_not_of("0123456789", at), text.size());
                return text.substr(std::exchange(at, end), end - at);
            };
            const std::string one = number(a, i), other = number(b, j);
            if (one != other)
                return one.size() != other.size() ? one.size() < other.size() : one < other;
        }
        else if (a[i] != b[j])
            return a[i] < b[j];
        else
            ++i, ++j;
    }
    return a.size() - i < b.size() - j;
}

// The images of floppies in a folder; none if it is a disk itself
std::vector<fs::path> ImagesIn(const fs::path &folder)
{
    std::vector<fs::path> images;
    std::error_code error;
    for (const fs::directory_entry &entry : fs::directory_iterator(folder, error))
        if (LooksLikeFloppy(entry.path()))
            images.push_back(entry.path());
    std::sort(images.begin(), images.end(), ComesBefore);
    return images;
}

std::shared_ptr<Disk> OpenOne(Files::Kind kind, const fs::path &path, std::string &error)
{
    std::error_code none;
    if (fs::is_directory(path, none))
    {
        std::string label;
        ShortName(path.filename().native(), label);
        std::erase(label, '.');
        return std::make_shared<HostFolder>(path, label, kind == Files::Kind::CdRom || access(path.c_str(), W_OK));
    }
    if (kind == Files::Kind::Floppy)
        return FloppyImage::Read(path, error);
    return CdImage::Read(path, error);
}

} // namespace

bool Disks::Open(Files::Kind kind, const std::vector<Path> &paths, std::vector<Set::One> &opened, std::string &error)
{
    for (const Path &path : paths)
    {
        const std::vector<Path> images = kind == Files::Kind::Floppy ? ImagesIn(path) : std::vector<Path>();
        for (const Path &one : images.empty() ? std::vector<Path>{path} : images)
        {
            std::string reason;
            std::shared_ptr<Disk> disk = OpenOne(kind, one, reason);
            if (!disk)
            {
                error = "cannot use " + one.string() + " as a " + (kind == Files::Kind::Floppy ? "floppy: " : "CD: ") + reason;
                return false;
            }
            const Path name = one.has_filename() ? one.filename() : one.parent_path().filename(); // a folder may have a / behind it
            opened.push_back({name.string(), std::move(disk)});
        }
    }
    return true;
}

void Disks::Notify(std::function<void()> function)
{
    const std::lock_guard lock(mutex);
    notify = std::move(function);
}

void Disks::Changed() const
{
    std::function<void()> tell;
    {
        const std::lock_guard lock(mutex);
        tell = notify;
    }
    if (tell)
        tell();
}

void Disks::ConnectTo(Files &drives)
{
    const std::lock_guard lock(mutex);
    files = &drives;
    floppies.drive = 0;
    drives.AddDrive(floppies.drive, Files::Kind::Floppy);
    cds.drive = Files::DriveC + 1;
    while (cds.drive + 1 < Files::DriveCount && drives.KindOf(cds.drive) != Files::Kind::None)
        ++cds.drive;
    for (Set *const set : {&floppies, &cds})
        if (set->is_in)
        {
            Insert(*set);
            drives.TakeChange(set->drive); // it was there when the PC started
        }
}

void Disks::Insert(Set &set) const
{
    set.is_in = true;
    if (!files)
        return;
    files->AddDrive(set.drive, set.kind);
    files->Insert(set.drive, set.all[set.current].disk);
}

bool Disks::Add(Files::Kind kind, const std::vector<Path> &paths, std::string &error)
{
    std::vector<Set::One> opened;
    if (!Open(kind, paths, opened, error))
        return false;
    {
        const std::lock_guard lock(mutex);
        Set &set = kind == Files::Kind::Floppy ? floppies : cds;
        const bool is_first = set.all.empty();
        std::move(opened.begin(), opened.end(), std::back_inserter(set.all));
        if (!is_first || set.all.empty())
            return true;
        Insert(set);
    }
    Changed();
    return true;
}

void Disks::ReplaceBy(Set &set, std::vector<Set::One> &opened) const
{
    if (opened.empty())
        return;
    set.all.swap(opened);
    set.current = 0;
    Insert(set);
}

bool Disks::Replace(std::vector<Path> paths, std::string &error)
{
    std::sort(paths.begin(), paths.end(), ComesBefore);
    std::vector<Set::One> new_floppies, new_cds;
    for (const Path &path : paths)
    {
        std::error_code none;
        const bool is_floppy = fs::is_directory(path, none) || (FloppyImage::HasSizeOfOne(path) && !HasEnding(path, {".ISO", ".CUE"}));
        if (!Open(is_floppy ? Files::Kind::Floppy : Files::Kind::CdRom, {path}, is_floppy ? new_floppies : new_cds, error))
            return false;
    }
    {
        const std::lock_guard lock(mutex);
        ReplaceBy(floppies, new_floppies);
        ReplaceBy(cds, new_cds);
    }
    Changed();
    return true;
}

bool Disks::ReplaceKind(Files::Kind kind, std::vector<Path> paths, std::string &error)
{
    std::sort(paths.begin(), paths.end(), ComesBefore);
    std::vector<Set::One> opened;
    if (!Open(kind, paths, opened, error))
        return false;
    {
        const std::lock_guard lock(mutex);
        ReplaceBy(kind == Files::Kind::Floppy ? floppies : cds, opened);
    }
    Changed();
    return true;
}

void Disks::PutInNext()
{
    {
        const std::lock_guard lock(mutex);
        Set &set = floppies.all.size() > 1 || cds.all.size() < 2 ? floppies : cds;
        const size_t count = set.all.size();
        if (!count)
            return;
        if (set.is_in)
            set.current = (set.current + 1) % count;
        Insert(set);
    }
    Changed();
}

Disks::Set *Disks::SetOf(char letter)
{
    const auto drive = unsigned(letter - 'A');
    return drive == floppies.drive ? &floppies : drive == cds.drive ? &cds : nullptr;
}

bool Disks::PutIn(char letter, size_t number)
{
    {
        const std::lock_guard lock(mutex);
        Set *const set = SetOf(letter);
        if (!set || number >= set->all.size())
            return false;
        set->current = number;
        Insert(*set);
    }
    Changed();
    return true;
}

bool Disks::Eject(char letter)
{
    {
        const std::lock_guard lock(mutex);
        Set *const set = SetOf(letter);
        if (!set || !files)
            return false;
        set->is_in = false;
        files->Insert(set->drive, nullptr);
    }
    Changed();
    return true;
}

std::vector<Disks::Drive> Disks::Drives() const
{
    const std::lock_guard lock(mutex);
    std::vector<Drive> drives;
    for (const Set *const set : {&floppies, &cds})
    {
        Drive drive{char('A' + set->drive), set->kind, {}, set->current, set->is_in};
        for (const Set::One &one : set->all)
            drive.names.push_back(one.name);
        drives.push_back(std::move(drive));
    }
    return drives;
}

std::string Disks::Drive::InIt() const
{
    if (!is_in)
        return "";
    return names[current] + (names.size() > 1 ? " (" + std::to_string(current + 1) + " of " + std::to_string(names.size()) + ")" : "");
}

std::string Disks::Title() const
{
    std::string title;
    for (const Drive &drive : Drives())
        if (drive.is_in)
            title.append(title.empty() ? "" : ", ").append(1, drive.letter).append(": ").append(drive.InIt());
    return title;
}

} // namespace neo3x
