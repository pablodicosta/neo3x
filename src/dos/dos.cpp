// SPDX-License-Identifier: GPL-2.0-or-later
#include "dos/dos.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <memory>
#include <string_view>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>
#include <utility>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/ldt.h"
#include "cpu/native_cpu.h"
#include "dos/files.h"

namespace neo3x
{

namespace
{

constexpr uint16_t Version = 0x0005; // 5.00, of Windows 3.1's time
constexpr unsigned SearchLimit = 64; // unfinished searches that are remembered
constexpr unsigned SetTime = 0x4000, NotWritten = 0x40, IsDevice = 0x80, IsNull = 4;
constexpr uint32_t TransferSize = 44;
// The disk that C: seems to be: FAT16, with clusters as large as that has at most
constexpr unsigned SectorSize = 512, ClusterSectors = 32, ReservedSectors = 1, FatCopies = 2, FatSectors = 256,
                   RootEntries = 512, HardDiskMedium = 0xf8;


} // namespace

Dos::OpenFile::~OpenFile()
{
    if (descriptor >= 0)
        close(descriptor);
}

Dos::Process &Dos::AddProcess(uint16_t psp, const Process *parent)
{
    Process &process = processes[psp];
    process = {};
    process.transfer_area = FarPointer(psp, 0x80);
    process.handles.resize(FirstHandles);
    if (parent)
    {
        process.place = parent->place;
        std::copy_n(parent->handles.begin(), StandardHandles, process.handles.begin());
        return process;
    }
    auto device = std::make_shared<OpenFile>();
    device->descriptor = open("/dev/null", O_RDWR | O_CLOEXEC);
    device->path = "CON";
    device->device = true;
    std::fill_n(process.handles.begin(), StandardHandles, device);
    return process;
}

bool Dos::Select(uint16_t psp)
{
    const auto found = processes.find(psp);
    if (found == processes.end())
        return false;
    current = &found->second;
    current_psp = psp;
    return true;
}

Dos::OpenFile *Dos::File(uint16_t handle) const
{
    return handle < current->handles.size() ? current->handles[handle].get() : nullptr;
}

std::string Dos::FullPathOf(std::string_view name, DosError &error) const
{
    std::string full;
    error = Files::FullPath(current->place, name, full);
    return full;
}

DosError Dos::PathAt(uint16_t selector, uint16_t offset, std::string &full) const
{
    std::string name;
    if (!guest.ReadString(FarPointer(selector, offset), name, 260))
        return PathNotFound;
    return Files::FullPath(current->place, name, full);
}

DosError Dos::AddHandle(std::shared_ptr<OpenFile> file, uint16_t &handle)
{
    const auto free = std::find(current->handles.begin(), current->handles.end(), nullptr);
    if (free == current->handles.end())
        return TooManyFiles;
    handle = uint16_t(free - current->handles.begin());
    *free = std::move(file);
    return NoError;
}

DosError Dos::OpenPath(const std::string &full, unsigned mode, uint16_t &handle)
{
    auto file = std::make_shared<OpenFile>();
    file->path = full;
    file->device = Files::IsDevice(full);
    const unsigned access = mode & 7;
    if (access > 2)
        return AccessDenied;
    file->readable = access != 1;
    file->writable = access != 0;
    const int flags = access == 0 ? O_RDONLY : access == 1 ? O_WRONLY : O_RDWR;
    if (file->device)
        file->descriptor = open("/dev/null", flags | O_CLOEXEC);
    else if (const DosError error = files.Open(full, flags, file->descriptor))
        return error;
    return AddHandle(std::move(file), handle);
}

DosError Dos::CreatePath(const std::string &full, unsigned attributes, bool only_new, uint16_t &handle)
{
    if (Files::IsDevice(full))
        return OpenPath(full, 2, handle);
    auto file = std::make_shared<OpenFile>();
    file->path = full;
    file->created = true;
    if (const DosError error = files.Create(full, attributes, only_new, file->descriptor))
        return error;
    on_change(full);
    return AddHandle(std::move(file), handle);
}

DosError Dos::Close(uint16_t handle)
{
    const OpenFile *const file = File(handle);
    if (!file)
        return BadHandle;
    if (clock_ahead.count() && !file->time_set && (file->created || file->written))
    {
        const timespec now[] = {{Now().tv_sec, 0}, {Now().tv_sec, 0}};
        futimens(file->descriptor, now);
    }
    current->handles[handle].reset();
    return NoError;
}

// Calls copy(host address, size) for each piece of a buffer in the guest,
// which may reach over several of a large block's selectors.
template <typename Copy>
DosError Dos::Transfer(uint32_t pointer, uint32_t count, uint32_t &done, Copy copy) const
{
    for (done = 0; done < count;)
    {
        const uint32_t offset = (pointer & 0xffff) + done;
        const auto selector = uint16_t(Selector(pointer) + (offset >> 16) * 8);
        const uint32_t size = std::min(count - done, 0x10000 - (offset & 0xffff));
        uint8_t *at = guest.ldt.Pointer(selector, offset & 0xffff, size);
        if (!at)
            return AccessDenied;
        const ssize_t moved = copy(at, size);
        if (moved < 0)
            return AccessDenied;
        done += uint32_t(moved);
        if (uint32_t(moved) < size)
            break;
    }
    return NoError;
}

DosError Dos::Read(uint16_t handle, uint32_t pointer, uint32_t count, uint32_t &done)
{
    done = 0;
    const OpenFile *file = File(handle);
    if (!file)
        return BadHandle;
    if (!file->readable)
        return AccessDenied;
    return Transfer(pointer, count, done, [&](uint8_t *at, uint32_t size) { return read(file->descriptor, at, size); });
}

DosError Dos::Write(uint16_t handle, uint32_t pointer, uint32_t count, uint32_t &done)
{
    done = 0;
    OpenFile *file = File(handle);
    if (!file)
        return BadHandle;
    if (!file->writable)
        return AccessDenied;
    file->written = true;
    on_change(file->path);
    // Writing nothing ends the file here.
    if (!count)
        return file->device || !ftruncate(file->descriptor, lseek(file->descriptor, 0, SEEK_CUR)) ? NoError : AccessDenied;
    return Transfer(pointer, count, done, [&](uint8_t *at, uint32_t size) { return write(file->descriptor, at, size); });
}

DosError Dos::Seek(uint16_t handle, int32_t distance, unsigned origin, uint32_t &position)
{
    const OpenFile *file = File(handle);
    if (!file)
        return BadHandle;
    if (origin > 2)
        return BadFunction;
    const off_t place = lseek(file->descriptor, origin == 0 ? off_t(uint32_t(distance)) : off_t(distance),
                              origin == 0 ? SEEK_SET : origin == 1 ? SEEK_CUR : SEEK_END);
    if (place < 0)
        return BadFunction;
    position = uint32_t(place);
    return NoError;
}

// The transfer area holds which search it is; the found names stay here.
DosError Dos::FindNext()
{
    uint8_t *area = guest.At(current->transfer_area, TransferSize);
    if (!area)
        return NoMoreFiles;
    const auto search = searches.find(Load32(area + 1));
    if (search == searches.end())
        return NoMoreFiles;
    if (search->second.next == search->second.found.size())
    {
        searches.erase(search);
        return NoMoreFiles;
    }
    const FileInfo &info = search->second.found[search->second.next++];
    area[0x15] = uint8_t(info.attributes);
    Store16(area + 0x16, info.time.time);
    Store16(area + 0x18, info.time.date);
    Store32(area + 0x1a, info.size);
    std::snprintf(reinterpret_cast<char *>(area + 0x1e), 13, "%s", info.name.c_str());
    return NoError;
}

DosError Dos::ExtendedOpen(Registers &r)
{
    std::string full;
    if (const DosError error = PathAt(r.ds, uint16_t(r.esi), full))
        return error;
    enum : uint16_t { Opened = 1, Created = 2, Replaced = 3 } action = Opened;
    const unsigned if_there = r.dx() & 15, if_missing = r.dx() >> 4 & 15;
    std::filesystem::path host;
    DosError error = files.Locate(full, host);
    if (error && error != FileNotFound)
        return error;
    uint16_t handle = 0;
    if (error)
    {
        if (!if_missing)
            return FileNotFound;
        action = Created;
        error = CreatePath(full, r.cx(), true, handle);
    }
    else if (if_there == 2)
    {
        action = Replaced;
        error = CreatePath(full, r.cx(), false, handle);
    }
    else
        error = if_there == 1 ? OpenPath(full, r.bx(), handle) : FileExists;
    if (error)
        return error;
    Registers::Low(r.eax, handle);
    Registers::Low(r.ecx, action);
    return NoError;
}

DosError Dos::DeviceControl(Registers &r, bool &known)
{
    const uint8_t function = uint8_t(r.eax);
    const unsigned drive = DriveOf(uint8_t(r.ebx));
    const OpenFile *file = File(r.bx());
    switch (function)
    {
    case 0x00: // device information
        if (!file)
            return BadHandle;
        Registers::Low(r.edx, uint16_t(file->device ? IsDevice | (file->path == "CON" ? 0x53 : IsNull)
                                                    : Files::DriveC | (file->written ? 0 : NotWritten) |
                                                          (file->time_set ? SetTime : 0)));
        Registers::Low(r.eax, r.dx());
        return NoError;
    case 0x01:
        return file ? NoError : BadHandle;
    case 0x06: // ready to read, to write
    case 0x07:
        if (!file)
            return BadHandle;
        r.eax = (r.eax & ~0xffu) | 0xff;
        return NoError;
    case 0x08: // can the disk be taken out?
        if (drive != Files::DriveC)
            return BadDrive;
        Registers::Low(r.eax, 1);
        return NoError;
    case 0x09: // is the drive on a network?
        if (drive != Files::DriveC)
            return BadDrive;
        Registers::Low(r.edx, 0);
        return NoError;
    case 0x0a:
        Registers::Low(r.edx, 0);
        return file ? NoError : BadHandle;
    case 0x0e: // several letters for one drive: no
    case 0x0f:
        r.eax &= ~0xffu;
        return drive == Files::DriveC ? NoError : BadDrive;
    case 0x0d: // for drives, by a second number: only 0860h, what kind of disk it is
        known = r.cx() == 0x0860;
        return known ? DiskParameters(r, drive) : BadFunction;
    default:
        known = false;
        return BadFunction;
    }
}

// A structure that begins with a request: bit 0 asks for the disk as it is.
DosError Dos::DiskParameters(const Registers &r, unsigned drive) const
{
    constexpr uint8_t HardDisk = 5, CannotBeTakenOut = 1;
    constexpr unsigned Heads = 16, TrackSectors = 63;
    uint8_t *const at = guest.At(FarPointer(r.ds, r.dx()), 38);
    if (drive != Files::DriveC || !at)
        return BadDrive;
    uint64_t total = 0, free = 0;
    files.Space(total, free);
    constexpr uint64_t Most = uint64_t(0xfff0) * ClusterSectors;
    const auto sectors = uint32_t(std::min(total / SectorSize, Most));
    at[1] = HardDisk;
    Store16(at + 2, CannotBeTakenOut);
    Store16(at + 4, sectors / (Heads * TrackSectors)); // cylinders
    at[6] = 0;
    // The parameters in its first sector
    std::memset(at + 7, 0, 31);
    Store16(at + 7, SectorSize);
    at[9] = ClusterSectors;
    Store16(at + 10, ReservedSectors);
    at[12] = FatCopies;
    Store16(at + 13, RootEntries);
    at[17] = HardDiskMedium;
    Store16(at + 18, FatSectors);
    Store16(at + 20, TrackSectors);
    Store16(at + 22, Heads);
    Store32(at + 24, TrackSectors); // in front of it
    Store32(at + 28, sectors);
    return NoError;
}

// The block in which DOS itself keeps what it knows of a disk (docs/KERNEL.md).
// Zero when there is no selector for it.
uint32_t Dos::DiskBlock()
{
    constexpr uint32_t Place = 0x700, Size = 33; // in the memory below 1 MB that DOS has on a PC
    constexpr unsigned EntrySize = 32, DriveC = Files::DriveC, None = 0xffff;
    if (!disk_selector)
    {
        const unsigned slot = guest.ldt.Allocate();
        std::string error;
        if (!slot || !guest.ldt.Set(slot, {Place, Size - 1}, error))
        {
            guest.ldt.Clear(slot);
            return 0;
        }
        disk_selector = Ldt::Selector(slot);
    }
    uint64_t total = 0, free = 0;
    files.Space(total, free);
    constexpr unsigned MostClusters = 0xfff0, Root = ReservedSectors + FatCopies * FatSectors;
    const auto clusters = unsigned(std::min<uint64_t>(total / SectorSize / ClusterSectors, MostClusters));
    uint8_t *const at = guest.memory.At(Place);
    std::memset(at, 0, Size);
    at[0] = at[1] = DriveC;
    Store16(at + 2, SectorSize);
    at[4] = ClusterSectors - 1;
    at[5] = uint8_t(std::countr_zero(ClusterSectors));
    Store16(at + 6, ReservedSectors);
    at[8] = FatCopies;
    Store16(at + 9, RootEntries);
    Store16(at + 0x0b, Root + RootEntries * EntrySize / SectorSize); // where the files begin
    Store16(at + 0x0d, clusters + 1);                                // the last one's number: they begin with 2
    Store16(at + 0x0f, FatSectors);
    Store16(at + 0x11, Root);
    at[0x17] = HardDiskMedium;
    Store32(at + 0x19, 0xffffffff); // no other disk
    Store16(at + 0x1f, None);       // the free clusters are not known
    return FarPointer(disk_selector, 0);
}

// Finds a file by a file control block, as programs for DOS 1 did. Only the
// disk's label is still asked for in this way.
DosError Dos::FindByBlock(Registers &r, bool &known)
{
    constexpr unsigned ExtendedSize = 7, EntrySize = 32, NameSize = 11;
    const uint8_t *const block = guest.At(FarPointer(r.ds, r.dx()), ExtendedSize + 1);
    known = block && block[0] == 0xff && block[6] == VolumeLabel;
    if (!known)
        return BadFunction;
    const unsigned drive = DriveOf(block[ExtendedSize]);
    std::vector<FileInfo> found;
    const bool first = uint8_t(r.eax >> 8) == 0x11;
    uint8_t *const area = guest.At(current->transfer_area, ExtendedSize + 1 + EntrySize);
    r.eax |= 0xff;
    if (!first || drive != Files::DriveC || !area || files.List("C:\\*.*", VolumeLabel, found))
        return NoError; // but with FFh
    std::memset(area, 0, ExtendedSize + 1 + EntrySize);
    area[0] = 0xff;
    area[6] = VolumeLabel;
    area[ExtendedSize] = uint8_t(drive + 1);
    uint8_t *const entry = area + ExtendedSize + 1;
    std::memset(entry, ' ', NameSize);
    std::copy_n(found[0].name.begin(), std::min<size_t>(found[0].name.size(), NameSize), entry);
    entry[NameSize] = VolumeLabel;
    r.eax &= ~0xffu;
    return NoError;
}

namespace
{

constexpr std::chrono::microseconds Day = std::chrono::hours(24);

std::chrono::microseconds SinceMidnight(const timeval &time)
{
    std::tm local = {};
    localtime_r(&time.tv_sec, &local);
    return std::chrono::hours(local.tm_hour) + std::chrono::minutes(local.tm_min) + std::chrono::seconds(local.tm_sec) +
           std::chrono::microseconds(time.tv_usec);
}

std::chrono::microseconds TimeOf(uint32_t ticks) { return int64_t(ticks) * Day / Dos::TicksOfDay; }

} // namespace

timeval Dos::Now()
{
    FollowTicks();
    return Clock();
}

timeval Dos::Clock() const
{
    timeval now;
    gettimeofday(&now, nullptr);
    const auto all = std::chrono::seconds(now.tv_sec) + std::chrono::microseconds(now.tv_usec) + clock_ahead;
    const auto whole = std::chrono::floor<std::chrono::seconds>(all);
    return {whole.count(), (all - whole).count()};
}

// DOS has its time from the BIOS's ticks: when a program changes them, it
// changes the time. Not by the difference, but to what they say: when the host
// was busy, the ticks are behind the clock.
void Dos::FollowTicks()
{
    const uint32_t found = Load32(guest.memory.At(BiosTicks));
    if (found == ticks)
        return;
    std::chrono::microseconds behind = SinceMidnight(Clock()) - TimeOf(ticks);
    if (behind < -Day / 2) // midnight is between them
        behind += Day;
    clock_ahead += TimeOf(found) - TimeOf(ticks) - behind;
    ticks = found;
}

void Dos::CountTick()
{
    FollowTicks();
    ticks = (ticks + 1) % TicksOfDay;
    Store32(guest.memory.At(BiosTicks), ticks);
}

void Dos::SetTicks()
{
    ticks = uint32_t(SinceMidnight(Now()) * TicksOfDay / Day);
    Store32(guest.memory.At(BiosTicks), ticks);
}

// Only the guest's clock, until neo3x ends. False if there is no such date or time.
bool Dos::SetClock(const Registers &r, bool date)
{
    const timeval now = Now();
    std::tm wanted = {};
    localtime_r(&now.tv_sec, &wanted);
    const int high = uint8_t(r.edx >> 8), low = uint8_t(r.edx);
    if (date)
    {
        wanted.tm_year = r.cx() - 1900;
        wanted.tm_mon = high - 1;
        wanted.tm_mday = low;
    }
    else
    {
        wanted.tm_hour = uint8_t(r.ecx >> 8);
        wanted.tm_min = uint8_t(r.ecx);
        wanted.tm_sec = high;
    }
    wanted.tm_isdst = -1;
    std::tm same = wanted;
    const std::time_t then = std::mktime(&same); // which makes 1 March out of 30 February
    if (r.cx() < 1980 && date)
        return false;
    if (date ? same.tm_mon != wanted.tm_mon || same.tm_mday != wanted.tm_mday || same.tm_year != wanted.tm_year || r.cx() > 2099
             : wanted.tm_hour > 23 || wanted.tm_min > 59 || wanted.tm_sec > 59 || low > 99)
        return false;
    clock_ahead += std::chrono::seconds(then - now.tv_sec);
    if (!date)
        clock_ahead += std::chrono::milliseconds(low * 10) - std::chrono::microseconds(now.tv_usec);
    SetTicks();
    return true;
}

DosError Dos::FileTime(Registers &r)
{
    OpenFile *file = File(r.bx());
    if (!file)
        return BadHandle;
    if (uint8_t(r.eax) == 0)
    {
        struct stat status = {};
        fstat(file->descriptor, &status);
        const DosTime stamp = DosTime::From(status.st_mtime);
        Registers::Low(r.ecx, stamp.time);
        Registers::Low(r.edx, stamp.date);
        return NoError;
    }
    if (uint8_t(r.eax) != 1)
        return BadFunction;
    file->time_set = true;
    const std::time_t seconds = DosTime{r.cx(), r.dx()}.Seconds();
    const timespec times[] = {{seconds, 0}, {seconds, 0}};
    return futimens(file->descriptor, times) ? AccessDenied : NoError;
}

DosError Dos::Serve(Registers &r, bool &known)
{
    const uint8_t function = uint8_t(r.eax >> 8), low = uint8_t(r.eax);
    const auto set_low = [&](unsigned value) { r.eax = (r.eax & ~0xffu) | (value & 0xff); };
    const auto pair = [](unsigned high, unsigned value) { return uint16_t(high << 8 | value); };
    std::string full;
    uint16_t handle = 0;
    uint32_t done = 0;
    switch (function)
    {
    case 0x0d: // write everything out; the host does
    case 0x2e: // verify
        return NoError;
    case 0x11: // and the next one
    case 0x12:
        return FindByBlock(r, known);
    case 0x0e: // select a drive; the number of drives
        if ((r.dx() & 0xff) == Files::DriveC)
            current->place.drive = Files::DriveC;
        set_low(26);
        return NoError;
    case 0x19:
        set_low(current->place.drive);
        return NoError;
    case 0x1a:
        current->transfer_area = FarPointer(r.ds, r.dx());
        return NoError;
    case 0x32: // the block of a drive
    {
        const unsigned drive = DriveOf(uint8_t(r.edx));
        const uint32_t block = drive == Files::DriveC ? DiskBlock() : 0;
        set_low(block ? 0 : 0xff);
        if (block)
        {
            r.ds = Selector(block);
            Registers::Low(r.ebx, uint16_t(block));
        }
        return NoError;
    }
    case 0x2f:
        r.es = Selector(current->transfer_area);
        Registers::Low(r.ebx, uint16_t(current->transfer_area));
        return NoError;
    case 0x2a: // the date
    case 0x2c: // the time
    {
        const timeval now = Now();
        std::tm t;
        localtime_r(&now.tv_sec, &t);
        if (function == 0x2a)
        {
            set_low(unsigned(t.tm_wday));
            Registers::Low(r.ecx, uint16_t(t.tm_year + 1900));
            Registers::Low(r.edx, pair(unsigned(t.tm_mon) + 1, unsigned(t.tm_mday)));
        }
        else
        {
            Registers::Low(r.ecx, pair(unsigned(t.tm_hour), unsigned(t.tm_min)));
            Registers::Low(r.edx, pair(unsigned(t.tm_sec), unsigned(now.tv_usec / 10000)));
        }
        return NoError;
    }
    case 0x2b:
    case 0x2d:
        set_low(SetClock(r, function == 0x2b) ? 0 : 0xff);
        return NoError;
    case 0x30:
        Registers::Low(r.eax, Version);
        Registers::Low(r.ebx, 0);
        Registers::Low(r.ecx, 0);
        return NoError;
    case 0x33: // Ctrl-Break checks: off; the drive DOS came from
        if (low == 0)
            Registers::Low(r.edx, uint16_t(r.dx() & 0xff00));
        else if (low == 5)
            Registers::Low(r.edx, uint16_t((r.dx() & 0xff00) | (Files::DriveC + 1)));
        return NoError;
    case 0x36: // free space, in clusters that a FAT16 disk can have
    {
        const unsigned drive = DriveOf(uint8_t(r.edx));
        if (drive != Files::DriveC)
        {
            Registers::Low(r.eax, 0xffff);
            return NoError;
        }
        constexpr uint64_t Cluster = uint64_t(ClusterSectors) * SectorSize, Most = 0xfff0;
        uint64_t total = 0, free = 0;
        files.Space(total, free);
        Registers::Low(r.eax, ClusterSectors);
        Registers::Low(r.ebx, uint16_t(std::min(free / Cluster, Most)));
        Registers::Low(r.ecx, SectorSize);
        Registers::Low(r.edx, uint16_t(std::min(total / Cluster, Most)));
        return NoError;
    }
    case 0x39:
        if (const DosError error = PathAt(r.ds, r.dx(), full))
            return error;
        return files.MakeDirectory(full);
    case 0x3a:
        if (const DosError error = PathAt(r.ds, r.dx(), full))
            return error;
        if (full.substr(3) == current->place.directory)
            return IsCurrentDirectory;
        return files.RemoveDirectory(full);
    case 0x3b:
        if (PathAt(r.ds, r.dx(), full) || !files.IsDirectory(full))
            return PathNotFound;
        current->place.directory = full.substr(3);
        return NoError;
    case 0x3c:
    case 0x5b:
        if (const DosError error = PathAt(r.ds, r.dx(), full))
            return error;
        if (const DosError error = CreatePath(full, r.cx(), function == 0x5b, handle))
            return error;
        Registers::Low(r.eax, handle);
        return NoError;
    case 0x3d:
        if (const DosError error = PathAt(r.ds, r.dx(), full))
            return error;
        if (const DosError error = OpenPath(full, low, handle))
            return error;
        Registers::Low(r.eax, handle);
        return NoError;
    case 0x3e:
        return Close(r.bx());
    case 0x3f:
    case 0x40:
    {
        const uint32_t pointer = FarPointer(r.ds, r.dx());
        if (const DosError error = function == 0x3f ? Read(r.bx(), pointer, r.cx(), done)
                                                    : Write(r.bx(), pointer, r.cx(), done))
            return error;
        Registers::Low(r.eax, uint16_t(done));
        return NoError;
    }
    case 0x41:
        if (const DosError error = PathAt(r.ds, r.dx(), full))
            return error;
        on_change(full);
        return files.Remove(full);
    case 0x42:
        if (const DosError error = Seek(r.bx(), int32_t(uint32_t(r.cx()) << 16 | r.dx()), low, done))
            return error;
        Registers::Low(r.edx, uint16_t(done >> 16));
        Registers::Low(r.eax, uint16_t(done));
        return NoError;
    case 0x43:
    {
        if (const DosError error = PathAt(r.ds, r.dx(), full))
            return error;
        if (low == 1)
            return files.SetAttributes(full, r.cx());
        unsigned attributes = 0;
        if (const DosError error = low ? BadFunction : files.Attributes(full, attributes))
            return error;
        Registers::Low(r.ecx, uint16_t(attributes));
        return NoError;
    }
    case 0x44:
        return DeviceControl(r, known);
    case 0x45: // another handle for the same file
        if (!File(r.bx()))
            return BadHandle;
        if (const DosError error = AddHandle(current->handles[r.bx()], handle))
            return error;
        Registers::Low(r.eax, handle);
        return NoError;
    case 0x46:
        if (!File(r.bx()) || r.cx() >= current->handles.size())
            return BadHandle;
        current->handles[r.cx()] = current->handles[r.bx()];
        return NoError;
    case 0x47:
    {
        const unsigned drive = DriveOf(uint8_t(r.edx));
        const std::string &directory = current->place.directory;
        uint8_t *at = guest.ldt.Pointer(r.ds, uint16_t(r.esi), uint32_t(directory.size()) + 1);
        if (drive != Files::DriveC || !at)
            return BadDrive;
        std::memcpy(at, directory.c_str(), directory.size() + 1);
        Registers::Low(r.eax, 0x100); // Write looks for the end of the text with AL
        return NoError;
    }
    case 0x4e:
    {
        std::string pattern;
        Search search;
        if (const DosError error = PathAt(r.ds, r.dx(), pattern))
            return error == FileNotFound ? NoMoreFiles : error;
        if (const DosError error = files.List(pattern, r.cx(), search.found))
            return error;
        uint8_t *area = guest.At(current->transfer_area, TransferSize);
        if (!area)
            return PathNotFound;
        if (searches.size() == SearchLimit)
            searches.erase(searches.begin());
        area[0] = Files::DriveC + 1;
        Store32(area + 1, next_search);
        searches[next_search++] = std::move(search);
        Registers::Low(r.eax, 0);
        return FindNext();
    }
    case 0x4f:
        Registers::Low(r.eax, 0);
        return FindNext();
    case 0x54:
        set_low(0);
        return NoError;
    case 0x56:
    {
        std::string to;
        if (const DosError error = PathAt(r.ds, r.dx(), full))
            return error;
        if (const DosError error = PathAt(r.es, uint16_t(r.edi), to))
            return error;
        on_change(full);
        on_change(to);
        return files.Rename(full, to);
    }
    case 0x57:
        return FileTime(r);
    case 0x59: // more about the last error: its class, what to do, where it was
        Registers::Low(r.eax, last_error);
        Registers::Low(r.ebx, last_error ? 0x0803 : 0);
        Registers::Low(r.ecx, uint16_t(0x0200 | (r.cx() & 0xff)));
        return NoError;
    case 0x5a: // a new file with a name of its own; the name goes behind the path
    {
        std::string name;
        if (!guest.ReadString(FarPointer(r.ds, r.dx()), name, 260))
            return PathNotFound;
        if (!name.empty() && name.back() != '\\' && name.back() != '/')
            name += '\\';
        uint8_t *at = guest.ldt.Pointer(r.ds, r.dx(), uint32_t(name.size()) + 9);
        if (!at)
            return PathNotFound;
        for (unsigned number = unsigned(std::time(nullptr)), i = 0; i < 0x1000; ++i)
        {
            char file[9];
            std::snprintf(file, sizeof file, "%08X", number + i);
            DosError error;
            full = FullPathOf(name + file, error);
            if (!error)
                error = CreatePath(full, r.cx(), true, handle);
            if (error == FileExists)
                continue;
            if (error)
                return error;
            std::memcpy(at, name.c_str(), name.size());
            std::memcpy(at + name.size(), file, sizeof file);
            Registers::Low(r.eax, handle);
            return NoError;
        }
        return AccessDenied;
    }
    case 0x5c: // locking a part of a file: there is nobody else
        return File(r.bx()) ? NoError : BadHandle;
    case 0x5f: // drives of a network, which there is not; known, but the same answer
        known = low == 2;
        return BadFunction;
    case 0x60: // The full name of a file: never works in Standard mode.
        return FileNotFound;
    case 0x66: // the code page; it cannot be changed without the file COUNTRY.SYS
        known = low == 1 || low == 2;
        if (low != 1)
            return known ? FileNotFound : BadFunction;
        Registers::Low(r.ebx, CodePage);
        Registers::Low(r.edx, CodePage);
        return NoError;
    case 0x67:
        if (r.bx() > current->handles.size())
            current->handles.resize(r.bx());
        return NoError;
    case 0x68:
        return File(r.bx()) ? NoError : BadHandle;
    case 0x6c:
        return ExtendedOpen(r);
    default:
        known = false;
        return BadFunction;
    }
}

bool Dos::Interrupt(Registers &r)
{
    bool known = true;
    const DosError error = Serve(r, known);
    // FileExists from opening is an error that a program sees as such; making
    // a directory or another name for a file gives "access denied" instead.
    r.eflags = error ? r.eflags | Registers::Carry : r.eflags & ~Registers::Carry;
    if (error)
    {
        Registers::Low(r.eax, error);
        last_error = error;
    }
    return known;
}

} // namespace neo3x
