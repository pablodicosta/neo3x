// SPDX-License-Identifier: GPL-2.0-or-later
// The floppies and CDs that the user gave to neo3x, and which of them is in its drive.
#pragma once
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "dos/disk.h"
#include "dos/files.h"

namespace neo3x
{

// May be used from any thread.
class Disks
{
  public:
    using Path = std::filesystem::path;

    // The drives of this Windows from now on. A: is always there, the one for CDs
    // from the first CD on; it is D:, or the next letter that no folder has.
    void ConnectTo(Files &drives);
    // More disks: images, folders as disks, or folders full of images. The first of all
    // goes into the drive. False with the reason if one cannot be used.
    bool Add(Files::Kind kind, const std::vector<Path> &paths, std::string &error);
    // The user came with other disks: these are now all that there are of their
    // kind, in the order of their names, and the first one goes into the drive.
    // The kind is what each of them looks like, or the one that was chosen.
    bool Replace(std::vector<Path> paths, std::string &error);
    bool ReplaceKind(Files::Kind kind, std::vector<Path> paths, std::string &error);
    // The next one, of the floppies if there are several. After the last one comes the first.
    void PutInNext();
    // The one with this number, from 0, goes into its drive.
    bool PutIn(char letter, size_t number);
    // Takes out the disk of this drive.
    bool Eject(char letter);
    struct Drive
    {
        char letter = 'A';
        Files::Kind kind = Files::Kind::Floppy;
        std::vector<std::string> names; // of all disks for it
        size_t current = 0;
        bool is_in = false;
        // "disk02.img (2 of 4)", or nothing if the drive is empty
        std::string InIt() const;
    };
    // The one for floppies and the one for CDs, also if there was no CD yet
    std::vector<Drive> Drives() const;
    // "A: disk02.img (2 of 4)", or nothing without disks
    std::string Title() const;
    // Called after each change, in the thread that made it
    void Notify(std::function<void()> function);

  private:
    struct Set
    {
        struct One
        {
            std::string name;
            std::shared_ptr<Disk> disk;
        };
        explicit Set(Files::Kind of) : kind(of) {}
        const Files::Kind kind;
        std::vector<One> all;
        size_t current = 0;
        bool is_in = false;
        unsigned drive = kind == Files::Kind::CdRom ? Files::DriveC + 1 : 0;
    };
    static bool Open(Files::Kind kind, const std::vector<Path> &paths, std::vector<Set::One> &opened, std::string &error);
    void Insert(Set &set) const;
    Set *SetOf(char letter);
    void ReplaceBy(Set &set, std::vector<Set::One> &opened) const;
    void Changed() const;

    mutable std::mutex mutex;
    Set floppies{Files::Kind::Floppy}, cds{Files::Kind::CdRom};
    Files *files = nullptr;
    std::function<void()> notify;
};

} // namespace neo3x
