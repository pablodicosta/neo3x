// SPDX-License-Identifier: GPL-2.0-or-later
// Who may open a file that is open already, and locks on parts of a file. In Enhanced mode it is always as with
// Microsoft's driver VSHARE.386, whose answers are in the program `shares`; a PC without it can load SHARE.EXE.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include "cpu/native_cpu.h"
#include "dos/disk.h"
#include "dos/dos.h"
#include "dos/files.h"

namespace neo3x
{

namespace
{

// The ways to open a file, in bits 4 to 6 of the mode: what nobody else may do
enum Sharing : unsigned
{
    Compatibility = 0, // as before DOS 3: others may open it in the same way only
    DenyAll = 1,
    DenyWrite = 2,
    DenyRead = 3,
};

bool Denies(unsigned sharing, unsigned access)
{
    return sharing == DenyAll || (sharing == DenyWrite && access != Dos::OnlyRead) || (sharing == DenyRead && access != Dos::OnlyWrite);
}

} // namespace

// Calls check(file) for each open file with this path until one is true. That of a duplicated handle comes more than once.
template <typename Check> bool Dos::AnyOpen(const std::string &full, Check check) const
{
    // The files of a CD are not SHARE's: MSCDEX has them, like those of a network.
    if (!has_share || files.KindOf(unsigned(full[0] - 'A')) == Files::Kind::CdRom)
        return false;
    return std::any_of(processes.begin(), processes.end(), [&](const auto &process) {
        return std::any_of(process.second.handles.begin(), process.second.handles.end(), [&](const std::shared_ptr<OpenFile> &file) {
            return file && !file->device && file->path == full && check(*file);
        });
    });
}

DosError Dos::CheckNotOpen(const std::string &full) const
{
    return AnyOpen(full, [](const OpenFile &) { return true; }) ? SharingViolation : NoError;
}

DosError Dos::CheckSharing(const std::string &full, unsigned mode) const
{
    const unsigned access = mode & AccessBits, sharing = SharingOf(mode);
    const bool refused = AnyOpen(full, [&](const OpenFile &other) {
        // A file that is read-only is opened for reading in any case: then the old way only keeps writers away.
        const auto meant = [&](unsigned one) {
            unsigned attributes = 0;
            return one == Compatibility && !files.Attributes(full, attributes) && attributes & ReadOnly ? unsigned(DenyWrite) : one;
        };
        unsigned theirs = meant(other.sharing), ours = meant(sharing);
        if (theirs == Compatibility && ours == Compatibility)
            return false;
        if (theirs == Compatibility || ours == Compatibility)
        {
            // The old way only keeps writers away, but it does not go together with one that keeps readers away.
            if (std::max(theirs, ours) == DenyRead)
                return true;
            (theirs == Compatibility ? theirs : ours) = DenyWrite;
        }
        return Denies(theirs, access) || Denies(ours, other.access);
    });
    return refused ? SharingViolation : NoError;
}

// Whether another open of the file has a lock on one of these bytes
DosError Dos::CheckLocks(const OpenFile &file, uint32_t count) const
{
    const int64_t place = file.device || !count ? -1 : file.file->Seek(0, SEEK_CUR);
    const bool locked = place >= 0 && AnyOpen(file.path, [&](const OpenFile &other) { return &other != &file && other.HasLock(uint64_t(place), count); });
    return locked ? LockViolation : NoError;
}

bool Dos::OpenFile::HasLock(uint64_t from, uint64_t count) const
{
    return std::any_of(locks.begin(), locks.end(), [&](const Range &one) { return from < one.from + one.count && one.from < from + count; });
}

DosError Dos::LockFile(const Registers &r)
{
    enum : uint8_t
    {
        Lock = 0,
        Unlock = 1,
    };
    const auto what = uint8_t(r.eax);
    if (what > Unlock)
        return BadFunction;
    OpenFile *const file = File(r.bx());
    if (!file)
        return BadHandle;
    if (!has_share)
        return BadFunction;
    const OpenFile::Range range{uint32_t(r.cx()) << 16 | r.dx(), uint32_t(uint16_t(r.esi)) << 16 | uint16_t(r.edi)};
    if (what == Unlock)
    {
        // Only as a whole, as it was locked
        const auto found = std::find_if(file->locks.begin(), file->locks.end(),
                                        [&](const OpenFile::Range &one) { return one.from == range.from && one.count == range.count; });
        if (found == file->locks.end())
            return LockViolation;
        file->locks.erase(found);
        return NoError;
    }
    if (AnyOpen(file->path, [&](const OpenFile &other) { return other.HasLock(range.from, range.count); }))
        return LockViolation;
    file->locks.push_back(range);
    return NoError;
}

} // namespace neo3x
