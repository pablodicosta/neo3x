// SPDX-License-Identifier: GPL-2.0-or-later
#include "dos/dos.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <functional>
#include <memory>
#include <string_view>
#include <sys/time.h>
#include <sys/types.h>
#include <utility>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/ldt.h"
#include "cpu/native_cpu.h"
#include "dos/disk.h"
#include "dos/files.h"
#include "dos/floppy_image.h"

namespace neo3x
{

namespace
{

constexpr uint16_t Version = 0x0005; // 5.00, of Windows 3.1's time
constexpr unsigned SearchLimit = 64; // unfinished searches that are remembered
constexpr unsigned SetTime = 0x4000, NotWritten = 0x40, IsDevice = 0x80, IsNull = 4;
constexpr uint32_t TransferSize = 44;
constexpr unsigned MostClusters = 0xfff0; // of FAT16

std::shared_ptr<DiskFile> Nothing(int flags = O_RDWR) { return std::make_shared<HostFile>(open("/dev/null", flags | O_CLOEXEC), false); }

} // namespace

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
    device->file = Nothing();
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

std::string Dos::DirectoryOf(unsigned drive) const
{
    const std::string &directory = drive == current->place.drive ? current->place.directory : directories[drive];
    const bool may_be_gone = !directory.empty() && files.IsRemovable(drive);
    return may_be_gone && !files.IsDirectory(std::string(1, char('A' + drive)) + ":\\" + directory) ? "" : directory;
}

std::string Dos::FullPathOf(std::string_view name, DosError &error) const
{
    Place place;
    place.drive = name.size() >= 2 && name[1] == ':' ? unsigned(UpperCase(name.substr(0, 1))[0] - 'A') : current->place.drive;
    if (place.drive < Files::DriveCount)
        place.directory = DirectoryOf(place.drive);
    std::string full;
    error = Files::FullPath(place, name, full);
    return full;
}

DosError Dos::PathAt(uint16_t selector, uint16_t offset, std::string &full) const
{
    std::string name;
    if (!guest.ReadString(FarPointer(selector, offset), name, 260))
        return PathNotFound;
    DosError error;
    full = FullPathOf(name, error);
    return error;
}

void Dos::SelectDrive(unsigned drive)
{
    if (files.KindOf(drive) == Files::Kind::None || drive == current->place.drive)
        return;
    directories[current->place.drive] = current->place.directory;
    current->place = {drive, directories[drive]};
}

DosError Dos::GoTo(const std::string &full)
{
    SelectDrive(unsigned(full[0] - 'A'));
    return ChangeDirectory(full);
}

DosError Dos::ChangeDirectory(const std::string &full)
{
    unsigned attributes = 0;
    if (const DosError error = files.Attributes(full, attributes); error || !(attributes & Directory))
        return error == NotReady ? error : PathNotFound;
    const auto drive = unsigned(full[0] - 'A');
    directories[drive] = full.substr(3);
    if (drive == current->place.drive)
        current->place.directory = directories[drive];
    return NoError;
}

void Dos::OpenFile::SetMode(unsigned mode)
{
    access = mode & AccessBits;
    sharing = SharingOf(mode);
    readable = access != OnlyWrite;
    writable = access != OnlyRead;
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
    const unsigned access = mode & AccessBits;
    if (access > ReadAndWrite || SharingOf(mode) > LastSharing)
        return BadAccess;
    file->SetMode(mode);
    static constexpr Disk::Access ways[] = {Disk::Access::Read, Disk::Access::Write, Disk::Access::Both};
    if (file->device)
        file->file = Nothing(access == 0 ? O_RDONLY : access == 1 ? O_WRONLY : O_RDWR);
    else if (const DosError error = files.Open(full, ways[access], file->file))
        return error;
    else if (const DosError violation = CheckSharing(full, mode))
        return violation;
    return AddHandle(std::move(file), handle);
}

// The mode: what function 6Ch says besides
DosError Dos::CreatePath(const std::string &full, unsigned attributes, bool only_new, uint16_t &handle, unsigned mode)
{
    if (Files::IsDevice(full))
        return OpenPath(full, mode, handle);
    if (!only_new) // in the place of one that may be open
        if (const DosError error = CheckSharing(full, mode))
            return error;
    auto file = std::make_shared<OpenFile>();
    file->path = full;
    file->SetMode(mode);
    file->created = true;
    if (const DosError error = files.Create(full, attributes, only_new, file->file))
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
        file->file->SetTime(Now().tv_sec);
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
    if (const DosError error = CheckLocks(*file, count))
        return error;
    // Only what the file has needs room: programs ask for more than their block can hold (program `reads`).
    std::vector<uint8_t> bytes(count);
    const ssize_t found = count ? file->file->Read(bytes.data(), count) : 0;
    if (found < 0)
        return AccessDenied;
    const DosError error = Transfer(pointer, uint32_t(found), done, [&](uint8_t *at, uint32_t size) {
        std::copy_n(bytes.begin() + ptrdiff_t(done), size, at);
        return ssize_t(size);
    });
    if (error)
        file->file->Seek(int64_t(done) - found, SEEK_CUR);
    return error;
}

DosError Dos::Write(uint16_t handle, uint32_t pointer, uint32_t count, uint32_t &done)
{
    done = 0;
    OpenFile *file = File(handle);
    if (!file)
        return BadHandle;
    if (!file->writable)
        return AccessDenied;
    if (file->file->IsProtected())
        return files.Protected(unsigned(file->path[0] - 'A'));
    if (const DosError error = CheckLocks(*file, count))
        return error;
    file->written = true;
    on_change(file->path);
    // Writing nothing ends the file here.
    if (!count)
        return file->device || file->file->EndHere() ? NoError : AccessDenied;
    return Transfer(pointer, count, done, [&](uint8_t *at, uint32_t size) { return file->file->Write(at, size); });
}

DosError Dos::Seek(uint16_t handle, int32_t distance, unsigned origin, uint32_t &position)
{
    const OpenFile *file = File(handle);
    if (!file)
        return BadHandle;
    if (origin > 2)
        return BadFunction;
    const int64_t place = file->file->Seek(origin == 0 ? int64_t(uint32_t(distance)) : int64_t(distance),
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
        error = CreatePath(full, r.cx(), true, handle, r.bx() & 0xff);
    }
    else if (if_there == 2)
    {
        action = Replaced;
        error = CreatePath(full, r.cx(), false, handle, r.bx() & 0xff);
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
    constexpr uint16_t OnNetwork = 0x1000, Elsewhere = 0x8000, OfFloppy = 0x08c2;
    const uint8_t function = uint8_t(r.eax);
    const unsigned drive = DriveOf(uint8_t(r.ebx));
    const Files::Kind kind = files.KindOf(drive);
    const OpenFile *file = File(r.bx());
    const auto drive_of_file = [&] { return unsigned(file->path[0] - 'A'); };
    const auto information = [&] {
        return uint16_t(file->device ? IsDevice | (file->path == "CON" ? 0x53 : IsNull)
                                     : drive_of_file() | (file->written ? 0 : NotWritten) | (file->time_set ? SetTime : 0));
    };
    if (function >= 0x08 && function != 0x0a && function <= 0x0f)
    {
        if (kind == Files::Kind::None)
            return BadDrive;
        if (kind == Files::Kind::CdRom && function != 0x09)
            return BadFunction;
    }
    switch (function)
    {
    case 0x00: // device information
        if (!file)
            return BadHandle;
        Registers::Low(r.edx, information());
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
        Registers::Low(r.eax, kind == Files::Kind::Floppy ? 0 : 1);
        return NoError;
    case 0x09: // is the drive on a network?
        Registers::Low(r.edx, kind == Files::Kind::CdRom ? OnNetwork : kind == Files::Kind::Floppy ? OfFloppy : uint16_t(0));
        return NoError;
    case 0x0a: // is the file?
        if (!file)
            return BadHandle;
        Registers::Low(r.edx, !file->device && files.KindOf(drive_of_file()) == Files::Kind::CdRom ? uint16_t(Elsewhere | information()) : uint16_t(0));
        return NoError;
    case 0x0e: // several letters for one drive: no
    case 0x0f:
        r.eax &= ~0xffu;
        return NoError;
    case 0x0d: // for drives, by a second number; 0860h: what kind of disk it is
        return r.cx() == 0x0860 ? DiskParameters(r, drive) : TrackControl(r, drive, known);
    default:
        known = false;
        return BadFunction;
    }
}

// Of the disk that is in the drive now
DosError Dos::ShapeOf(unsigned drive, DiskShape &shape) const
{
    std::shared_ptr<Disk> disk;
    if (const DosError error = files.DiskIn(drive, disk))
        return error == NotReady ? error : BadDrive;
    shape = disk->Shape();
    // A folder that stands for a floppy
    if (files.KindOf(drive) == Files::Kind::Floppy && shape.fat_sectors > FloppyImage::UsualShape().fat_sectors)
        shape = FloppyImage::UsualShape();
    return NoError;
}

// A structure that begins with a request: bit 0 asks for the disk as it is, not
// for what the drive is made for.
DosError Dos::DiskParameters(const Registers &r, unsigned drive) const
{
    constexpr uint8_t HardDisk = 5, FloppyDrive = 7, AsItIs = 1; // 7: for 1.44 MB
    uint8_t *const at = guest.At(FarPointer(r.ds, r.dx()), 38);
    if (!at)
        return BadDrive;
    const bool is_floppy = files.KindOf(drive) == Files::Kind::Floppy;
    DiskShape shape = FloppyImage::UsualShape();
    if (!is_floppy || at[0] & AsItIs)
        if (const DosError error = ShapeOf(drive, shape))
            return error;
    at[1] = is_floppy ? FloppyDrive : HardDisk;
    Store16(at + 2, is_floppy ? 0 : 1); // whether it cannot be taken out
    Store16(at + 4, uint16_t(shape.sectors / (shape.heads * shape.track_sectors))); // cylinders
    at[6] = 0;
    // The parameters in its first sector
    std::memset(at + 7, 0, 31);
    shape.StoreTo(at + 7);
    Store32(at + 24, is_floppy ? 0 : shape.track_sectors); // in front of it
    Store32(at + 28, shape.sectors);
    return NoError;
}

// The selector for what programs read of DOS itself: the block of a drive, and whether DOS is at work
uint16_t Dos::OwnSegment()
{
    if (!own_selector)
    {
        const unsigned slot = guest.ldt.Allocate();
        std::string error;
        if (slot && guest.ldt.Set(slot, {OwnPlace, OwnSize - 1}, error))
            own_selector = Ldt::Selector(slot);
        else
            guest.ldt.Clear(slot);
    }
    return own_selector;
}

namespace
{

// What a drive's block says about its disk
void FillBlock(uint8_t *at, const DiskShape &shape)
{
    Store16(at + 2, uint16_t(shape.sector_size));
    at[4] = uint8_t(shape.cluster_sectors - 1);
    at[5] = uint8_t(std::countr_zero(shape.cluster_sectors));
    Store16(at + 6, uint16_t(shape.reserved));
    at[8] = uint8_t(shape.fats);
    Store16(at + 9, uint16_t(shape.root_entries));
    Store16(at + 0x0b, uint16_t(shape.FirstDataSector())); // where the files begin
    Store16(at + 0x0d, uint16_t(shape.Clusters() + 1)); // the last one's number: they begin with 2
    Store16(at + 0x0f, uint16_t(shape.fat_sectors));
    Store16(at + 0x11, uint16_t(shape.RootSector()));
    at[0x17] = shape.medium;
}

} // namespace

// 53h: such a block from the parameters of a first sector, for programs that format disks
DosError Dos::BlockFromParameters(const Registers &r) const
{
    const uint8_t *const parameters = guest.At(FarPointer(r.ds, uint16_t(r.esi)), 17);
    uint8_t *const at = guest.At(FarPointer(r.es, uint16_t(r.ebp)), 0x21);
    if (!parameters || !at)
        return AccessDenied;
    const DiskShape shape = DiskShape::From(parameters);
    if (!shape.sector_size || !shape.cluster_sectors)
        return AccessDenied;
    FillBlock(at, shape);
    return NoError;
}

uint32_t Dos::DriveTable()
{
    // Of a drive for 1.44 MB, as the BIOS describes it: 512 bytes, 18 sectors in a track, F6h in new ones
    constexpr uint8_t Table[] = {0xdf, 0x02, 0x25, 0x02, 18, 0x1b, 0xff, 0x6c, NewByte, 0x0f, 0x08};
    if (!OwnSegment())
        return 0;
    std::copy(std::begin(Table), std::end(Table), guest.memory.At(OwnPlace) + DriveTablePlace);
    return FarPointer(own_selector, DriveTablePlace);
}

// The block in which DOS itself keeps what it knows of a disk (docs/KERNEL.md).
// Zero when there is no selector for it, or none for such a drive.
DosError Dos::DiskBlock(unsigned drive, uint32_t &block)
{
    constexpr uint32_t Size = 33;
    constexpr unsigned None = 0xffff;
    block = 0;
    DiskShape shape;
    if (files.KindOf(drive) == Files::Kind::CdRom)
        return NoError;
    if (const DosError error = ShapeOf(drive, shape))
        return error == NotReady ? error : NoError;
    if (!OwnSegment())
        return NoError;
    uint8_t *const at = guest.memory.At(OwnPlace);
    std::memset(at, 0, Size);
    at[0] = at[1] = uint8_t(drive);
    FillBlock(at, shape);
    Store32(at + 0x19, 0xffffffff); // no other disk
    Store16(at + 0x1f, None);       // the free clusters are not known
    block = FarPointer(own_selector, 0);
    return NoError;
}

// In clusters that a FAT16 disk can have
DosError Dos::FreeSpace(Registers &r, unsigned drive) const
{
    std::shared_ptr<Disk> disk;
    DiskShape shape;
    if (files.KindOf(drive) == Files::Kind::None)
    {
        Registers::Low(r.eax, 0xffff);
        return NoError;
    }
    if (const DosError error = files.DiskIn(drive, disk) ? files.DiskIn(drive, disk) : ShapeOf(drive, shape))
        return error;
    // MSCDEX says the same for every CD: the largest that DOS can count, and nothing free.
    const bool on_cd = files.KindOf(drive) == Files::Kind::CdRom;
    const unsigned cluster_sectors = on_cd ? 2 : shape.cluster_sectors, all = on_cd ? 0x7fff : shape.Clusters();
    const uint64_t cluster = uint64_t(cluster_sectors) * shape.sector_size;
    Registers::Low(r.eax, uint16_t(cluster_sectors));
    Registers::Low(r.ebx, uint16_t(std::min<uint64_t>(disk->FreeBytes() / cluster, MostClusters)));
    Registers::Low(r.ecx, uint16_t(shape.sector_size));
    Registers::Low(r.edx, uint16_t(std::min(all, MostClusters)));
    return NoError;
}

// How it is divided, as FreeSpace tells it, and a byte for its kind: F8h for a hard disk
DosError Dos::TellKindOfDisk(Registers &r, unsigned drive)
{
    Registers told = r;
    DiskShape shape;
    if (const DosError error = FreeSpace(told, drive))
        return error;
    if (told.ax() == 0xffff || ShapeOf(drive, shape) || !OwnSegment())
    {
        r.eax |= 0xff;
        return NoError;
    }
    guest.memory.At(OwnPlace)[KindOfDisk] = shape.medium;
    Registers::Low(r.eax, uint16_t((r.ax() & 0xff00) | told.ax()));
    Registers::Low(r.ecx, told.cx());
    Registers::Low(r.edx, told.dx());
    r.ds = OwnSegment();
    Registers::Low(r.ebx, KindOfDisk);
    return NoError;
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
    const bool first = uint8_t(r.eax >> 8) == 0x11;
    uint8_t *const area = guest.At(current->transfer_area, ExtendedSize + 1 + EntrySize);
    std::shared_ptr<Disk> disk;
    const DosError error = files.DiskIn(drive, disk);
    if (error == NotReady)
        return error;
    const std::string label = error ? "" : disk->Label();
    r.eax |= 0xff;
    if (!first || !area || label.empty())
        return NoError; // but with FFh
    std::memset(area, 0, ExtendedSize + 1 + EntrySize);
    area[0] = 0xff;
    area[6] = VolumeLabel;
    area[ExtendedSize] = uint8_t(drive + 1);
    uint8_t *const entry = area + ExtendedSize + 1;
    std::memset(entry, ' ', NameSize);
    std::copy_n(label.begin(), std::min<size_t>(label.size(), NameSize), entry);
    entry[NameSize] = uint8_t(files.KindOf(drive) == Files::Kind::CdRom ? VolumeLabel | ReadOnly : unsigned(VolumeLabel));
    r.eax &= ~0xffu;
    return NoError;
}

// The same structure, in programs that change a label: 13h removes it, 17h gives it another name, which
// is behind the first one. 16h would make one, but DOS only does that with 3Ch.
DosError Dos::ChangeLabel(Registers &r, bool &known)
{
    constexpr unsigned ExtendedSize = 7, NameSize = 11, NewNameAt = ExtendedSize + 0x11;
    const auto function = uint8_t(r.eax >> 8);
    const uint8_t *const block = guest.At(FarPointer(r.ds, r.dx()), NewNameAt + NameSize);
    known = block && block[0] == 0xff && block[6] == VolumeLabel;
    if (!known)
        return BadFunction;
    std::shared_ptr<Disk> disk;
    const DosError missing = files.DiskIn(DriveOf(block[ExtendedSize]), disk);
    if (missing == NotReady)
        return missing;
    r.eax |= 0xff;
    if (missing || function == 0x16)
        return NoError; // but with FFh
    std::string label = disk->Label();
    label.resize(NameSize, ' ');
    const auto *const wanted = reinterpret_cast<const char *>(block + ExtendedSize + 1);
    if (!std::equal(label.begin(), label.end(), wanted, [](char has, char wants) { return wants == '?' || has == wants; }))
        return NoError;
    for (unsigned i = 0; i < NameSize; ++i)
        if (block[NewNameAt + i] != '?')
            label[i] = char(block[NewNameAt + i]);
    const DosError error = disk->Relabel(function == 0x13 ? "" : UpperCase(label));
    if (error == WriteProtected)
        return files.Protected(DriveOf(block[ExtendedSize]));
    if (!error)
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
    if (found == ticks || !follows_ticks)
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
    if (follows_ticks)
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
        const DosTime stamp = file->file->Time();
        Registers::Low(r.ecx, stamp.time);
        Registers::Low(r.edx, stamp.date);
        return NoError;
    }
    if (uint8_t(r.eax) != 1)
        return BadFunction;
    file->time_set = true;
    return file->file->SetTime(DosTime{r.cx(), r.dx()}.Seconds()) ? NoError : AccessDenied;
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
    case 0x13: // for labels
    case 0x16:
    case 0x17:
        return ChangeLabel(r, known);
    case 0x53:
        return BlockFromParameters(r);
    case 0x0e: // select a drive; the number of drives
        SelectDrive(r.dx() & 0xff);
        set_low(Files::DriveCount);
        return NoError;
    case 0x19:
        set_low(current->place.drive);
        return NoError;
    case 0x1b:
        return TellKindOfDisk(r, DriveOf(0));
    case 0x1c:
        return TellKindOfDisk(r, DriveOf(uint8_t(r.edx)));
    case 0x1a:
        current->transfer_area = FarPointer(r.ds, r.dx());
        return NoError;
    case 0x32: // the block of a drive
    {
        uint32_t block = 0;
        if (const DosError error = DiskBlock(DriveOf(uint8_t(r.edx)), block))
            return error;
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
    case 0x34: // where a byte says whether DOS is at work: never while a program can look
        r.es = OwnSegment();
        Registers::Low(r.ebx, AtWork);
        return NoError;
    case 0x36:
        return FreeSpace(r, DriveOf(uint8_t(r.edx)));
    case 0x39:
        if (const DosError error = PathAt(r.ds, r.dx(), full))
            return error;
        return files.MakeDirectory(full);
    case 0x3a:
        if (const DosError error = PathAt(r.ds, r.dx(), full))
            return error;
        if (full.substr(3) == DirectoryOf(unsigned(full[0] - 'A')))
            return IsCurrentDirectory;
        return files.RemoveDirectory(full);
    case 0x3b:
        return PathAt(r.ds, r.dx(), full) ? PathNotFound : ChangeDirectory(full);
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
        if (CheckNotOpen(full))
            return AccessDenied;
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
        {
            const DosError error = CheckNotOpen(full);
            return error ? error : files.SetAttributes(full, r.cx());
        }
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
        std::shared_ptr<Disk> disk;
        const DosError error = files.DiskIn(drive, disk);
        if (error && !(error == NotReady && files.KindOf(drive) == Files::Kind::CdRom)) // MSCDEX does not look
            return error == NotReady ? error : BadDrive;
        const std::string directory = DirectoryOf(drive);
        uint8_t *at = guest.ldt.Pointer(r.ds, uint16_t(r.esi), uint32_t(directory.size()) + 1);
        if (!at)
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
        area[0] = uint8_t(pattern[0] - 'A' + 1);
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
        if (const DosError error = CheckNotOpen(full))
            return error;
        on_change(full);
        on_change(to);
        return files.Rename(full, to);
    }
    case 0x57:
        return FileTime(r);
    case 0x59: // more about the last error: its class, what to do, where it was
    {
        // Its class, and what to do about it
        const uint16_t kind = last_error == WriteProtected                                      ? 0x0b07
                              : last_error == NotReady                                          ? 0x0507
                              : last_error == SharingViolation || last_error == LockViolation ? 0x0a02 // it is locked; try later
                              : last_error == BadFunction                                       ? 0x0704
                                                                                                : 0x0803;
        Registers::Low(r.eax, last_error);
        Registers::Low(r.ebx, last_error ? kind : uint16_t(0));
        Registers::Low(r.ecx, uint16_t(0x0200 | (r.cx() & 0xff)));
        return NoError;
    }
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
    case 0x5c:
        return LockFile(r);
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

DosError Dos::WithDisk(const std::function<DosError()> &work) const
{
    for (;;)
    {
        const DosError error = work();
        if ((error != NotReady && error != WriteProtected) || !on_disk_error(files.FailedDrive(), error))
            return error;
    }
}

// As MS-DOS answers when the function for critical errors says "fail" (docs/KERNEL.md)
DosError Dos::AfterFailure(uint8_t function, DosError error) const
{
    if (error == WriteProtected || error == SharingViolation || (error == LockViolation && function != 0x5c))
        return AccessDenied;
    if (error != NotReady)
        return error;
    if (files.KindOf(files.FailedDrive()) == Files::Kind::CdRom) // MSCDEX
        return function == 0x3b ? PathNotFound : function == 0x4e ? NoMoreFiles : AccessDenied;
    switch (function)
    {
    case 0x3f:
    case 0x40:
    case 0x44:
        return AccessDenied;
    case 0x47:
        return BadDrive;
    default:
        return PathNotFound;
    }
}

bool Dos::Interrupt(Registers &r)
{
    constexpr uint8_t LongNames = 0x71;
    bool known = true;
    const auto function = uint8_t(r.eax >> 8);
    if (!HasFunction(function))
    {
        // Of the functions for long names, which came with Windows 95, programs ask whether they are there.
        Registers::Low(r.eax, uint16_t(r.ax() & 0xff00));
        if (function == LongNames)
            r.eflags |= Registers::Carry;
        return function == LongNames;
    }
    const DosError failure = WithDisk([&] { return Serve(r, known); });
    DosError error = AfterFailure(function, failure);
    if (failure == NotReady && (function == 0x11 || function == 0x1b || function == 0x1c || function == 0x32 || function == 0x36))
    {
        // These have no error, only an answer that says it.
        Registers::Low(r.eax, function == 0x36 ? uint16_t(0xffff) : uint16_t(r.ax() | 0xff));
        last_error = failure;
        error = NoError;
    }
    // FileExists from opening is an error that a program sees as such; making
    // a directory or another name for a file gives "access denied" instead.
    const bool leaves_flags = function == 0x1b || function == 0x1c || function == 0x34; // these have no errors
    if (error || !leaves_flags)
        r.eflags = error ? r.eflags | Registers::Carry : r.eflags & ~Registers::Carry;
    if (error)
    {
        Registers::Low(r.eax, error);
        last_error = failure;
    }
    return known;
}

} // namespace neo3x
