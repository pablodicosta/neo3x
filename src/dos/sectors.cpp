// SPDX-License-Identifier: GPL-2.0-or-later
// Programs that read or write a disk sector by sector: INT 25h and 26h of DOS, and INT 13h
// of the BIOS. Only the image of a floppy has sectors; folders have files.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <string_view>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/native_cpu.h"
#include "dos/disk.h"
#include "dos/dos.h"
#include "dos/files.h"

namespace neo3x
{

namespace
{

// The first sector of a hard disk, which is a folder here. Programs that format a floppy copy it there,
// and put the floppy's parameters into it. A PC that starts from such a disk only shows the message.
std::vector<uint8_t> BootSector(const DiskShape &shape)
{
    constexpr size_t ParametersAt = 11, DriveAt = 0x24, CodeAt = 0x3e, EndAt = 510;
    constexpr uint8_t Start[] = {0xeb, CodeAt - 2, 0x90, 'N', 'E', 'O', '3', 'X', ' ', ' ', ' '}; // jmp CodeAt; nop
    constexpr uint8_t Code[] = {0x31, 0xc0,       // xor ax, ax
                                0x8e, 0xd8,       // mov ds, ax
                                0xfc,             // cld
                                0xbe, 0x5a, 0x7c, // mov si, 7C5Ah: the message, behind this code
                                0xac,             // next: lodsb
                                0x84, 0xc0,       // test al, al
                                0x74, 0x09,       // jz end
                                0xb4, 0x0e,       // mov ah, 0Eh
                                0xbb, 0x07, 0x00, // mov bx, 7
                                0xcd, 0x10,       // int 10h: shows the letter
                                0xeb, 0xf2,       // jmp next
                                0x31, 0xc0,       // end: xor ax, ax
                                0xcd, 0x16,       // int 16h: waits for a key
                                0xcd, 0x19};      // int 19h: starts the PC again
    constexpr std::string_view Message = "This disk cannot start a PC. Take it out and press a key.\r\n";
    constexpr std::string_view Names = "NO NAME    FAT12   "; // the label and the system
    std::vector<uint8_t> sector(shape.sector_size);
    std::copy(std::begin(Start), std::end(Start), sector.begin());
    shape.StoreTo(&sector[ParametersAt]);
    sector[DriveAt] = 0x80;
    sector[DriveAt + 2] = 0x29; // a number and the names follow
    std::copy(Names.begin(), Names.end(), sector.begin() + DriveAt + 7);
    std::copy(Message.begin(), Message.end(), std::copy(std::begin(Code), std::end(Code), sector.begin() + CodeAt));
    sector[EndAt] = 0x55;
    sector[EndAt + 1] = 0xaa;
    return sector;
}

} // namespace

bool Dos::CopySectors(Disk &disk, uint32_t first, uint32_t count, uint32_t pointer, bool write) const
{
    std::vector<uint8_t> all(size_t(count) * disk.Shape().sector_size);
    return (write || disk.ReadSectors(first, count, all.data())) && CopyBytes(all, pointer, write) &&
           (!write || disk.WriteSectors(first, count, all.data()));
}

bool Dos::CopyBytes(std::vector<uint8_t> &all, uint32_t pointer, bool write) const
{
    uint32_t done = 0;
    for (uint32_t selector = Selector(pointer), offset = pointer & 0xffff; done < all.size(); selector += 8, offset = 0)
    {
        const uint32_t size = std::min(uint32_t(all.size()) - done, 0x10000 - offset);
        uint8_t *const at = guest.At(FarPointer(uint16_t(selector), uint16_t(offset)), size);
        if (!at)
            return false;
        if (write)
            std::copy_n(at, size, &all[done]);
        else
            std::copy_n(&all[done], size, at);
        done += size;
    }
    return true;
}

// CX sectors from DX on, to DS:BX; or, with CX = FFFFh, as a packet at DS:BX says
uint16_t Dos::Sectors(const Registers &r, bool write) const
{
    constexpr uint16_t UnknownUnit = 0x0201, NotThere = 0x0408, IsProtected = 0x0300, IsNotReady = 0x8002;
    constexpr uint16_t TooLarge = 0x0207; // for a disk with more sectors than 16 bits can count
    constexpr unsigned PacketSize = 10;
    const unsigned drive = r.eax & 0xff;
    std::shared_ptr<Disk> disk;
    if (const DosError error = files.DiskIn(drive, disk))
        return error == NotReady ? IsNotReady : UnknownUnit;
    if (files.KindOf(drive) == Files::Kind::CdRom) // MSCDEX has it
        return TooLarge;
    if (write && disk->IsProtected())
        return IsProtected;
    uint32_t first = r.dx(), count = r.cx(), pointer = FarPointer(r.ds, r.bx());
    if (count != 0xffff && disk->Shape().sectors > 0xffff)
        return TooLarge;
    if (count == 0xffff)
    {
        const uint8_t *const packet = guest.At(pointer, PacketSize);
        if (!packet)
            return NotThere;
        first = Load32(packet);
        count = Load16(packet + 4);
        pointer = Load32(packet + 6);
    }
    if (files.KindOf(drive) == Files::Kind::HardDisk) // there are only files, but for the first sector
    {
        std::vector<uint8_t> boot = BootSector(disk->Shape());
        return !write && first == 0 && count == 1 && CopyBytes(boot, pointer, false) ? uint16_t(0) : IsNotReady;
    }
    return CopySectors(*disk, first, count, pointer, write) ? uint16_t(0) : NotThere;
}

// With the byte that the BIOS's table has. Only as the disk is divided already: an image cannot be made larger.
DosError Dos::FormatTrack(unsigned drive, unsigned track, unsigned head, unsigned count) const
{
    std::shared_ptr<Disk> disk;
    DiskShape shape;
    if (const DosError error = files.DiskIn(drive, disk) ? files.DiskIn(drive, disk) : ShapeOf(drive, shape))
        return error;
    if (disk->IsProtected())
        return WriteProtected;
    const uint32_t first = (track * shape.heads + head) * shape.track_sectors;
    const std::vector<uint8_t> empty(size_t(shape.track_sectors) * shape.sector_size, NewByte);
    const bool fits = head < shape.heads && count == shape.track_sectors && first + count <= shape.sectors;
    return fits && disk->WriteSectors(first, count, empty.data()) ? NoError : AccessDenied;
}

// INT 21h 440Dh, for programs that format and copy disks. The structure at DS:DX has the head and the track
// behind its first byte.
DosError Dos::TrackControl(const Registers &r, unsigned drive, bool &known)
{
    enum : uint16_t
    {
        SetParameters = 0x0840,
        Write = 0x0841,
        Format = 0x0842,
        SetAccess = 0x0847,
        Read = 0x0861,
        Verify = 0x0862,
        IsAccessible = 0x0867,
        KindOfDisk = 0x0868
    };
    constexpr unsigned SectorsAt = 38; // behind the parameters
    const uint16_t function = r.cx();
    uint8_t *const at = guest.At(FarPointer(r.ds, r.dx()), function == SetParameters ? SectorsAt + 2 : function == Write || function == Read ? 13 : 5);
    known = function == SetParameters || function == Write || function == Format || function == SetAccess || function == Read || function == Verify ||
            function == IsAccessible || function == KindOfDisk;
    if (!known)
        return BadFunction;
    if (function == KindOfDisk || (!at && function != SetAccess && function != IsAccessible))
        return AccessDenied; // the first one always, as on the original
    if (function == SetAccess || function == IsAccessible)
        return NoError;
    if (function == SetParameters)
    {
        format_sectors = Load16(at + SectorsAt);
        return NoError;
    }
    const unsigned head = Load16(at + 1), track = Load16(at + 3);
    if (function == Format && at[0] & 1) // only whether the drive can do it so
    {
        at[0] = 1;
        return NoError;
    }
    if (files.KindOf(drive) != Files::Kind::Floppy)
        return function == Verify ? NoError : AccessDenied;
    std::shared_ptr<Disk> disk;
    DiskShape shape;
    if (const DosError error = files.DiskIn(drive, disk) ? files.DiskIn(drive, disk) : ShapeOf(drive, shape))
        return error;
    if (function == Format && disk->IsProtected())
        return files.Protected(drive);
    if (function == Format)
        return FormatTrack(drive, track, head, format_sectors ? format_sectors : shape.track_sectors);
    const uint32_t first = (track * shape.heads + head) * shape.track_sectors;
    if (head >= shape.heads || first >= shape.sectors)
        return AccessDenied;
    if (function == Verify)
        return NoError;
    if (function == Write && disk->IsProtected())
        return files.Protected(drive);
    return CopySectors(*disk, first + Load16(at + 5), Load16(at + 7), Load32(at + 9), function == Write) ? NoError : AccessDenied;
}

// Of the BIOS: DL the drive, DH the side, CX the track and the sector, AL how many,
// ES:BX where to. AH says what went wrong, with the carry flag.
void Dos::BiosDisk(Registers &r) const
{
    enum : uint8_t
    {
        Fine = 0,
        BadCommand = 1,
        IsProtected = 3,
        NoSuchSector = 4,
        TimedOut = 0x80
    };
    const auto function = uint8_t(r.eax >> 8), side = uint8_t(r.edx >> 8), sector = uint8_t(r.ecx), track = uint8_t(r.ecx >> 8);
    const unsigned drive = r.edx & 0xff, count = r.eax & 0xff;
    const auto answer = [&](uint8_t error) {
        Registers::Low(r.eax, uint16_t(error << 8 | (error ? 0 : r.eax & 0xff)));
        r.eflags = error ? r.eflags | Registers::Carry : r.eflags & ~Registers::Carry;
    };
    if (files.KindOf(drive) != Files::Kind::Floppy)
        return answer(BadCommand);
    std::shared_ptr<Disk> disk;
    DiskShape shape;
    const bool is_in = !files.DiskIn(drive, disk) && !ShapeOf(drive, shape);
    switch (function)
    {
    case 0x00:
        return answer(Fine);
    case 0x02: // read, write, and look whether it can be read
    case 0x03:
    case 0x04:
    {
        if (!is_in)
            return answer(TimedOut);
        if (function == 0x03 && disk->IsProtected())
            return answer(IsProtected);
        const uint32_t first = (uint32_t(track) * shape.heads + side) * shape.track_sectors + sector - 1;
        const bool good = sector && sector <= shape.track_sectors && side < shape.heads &&
                          (function == 0x04 || CopySectors(*disk, first, count, FarPointer(r.es, r.bx()), function == 0x03));
        return answer(good ? Fine : NoSuchSector);
    }
    case 0x05: // format a track
    {
        const DosError error = is_in ? FormatTrack(drive, track, side, count) : NotReady;
        return answer(error == WriteProtected ? IsProtected : error == NotReady ? TimedOut : error ? NoSuchSector : Fine);
    }
    case 0x08: // for 1.44 MB: 80 tracks of 18 sectors, two sides; one such drive
        Registers::Low(r.eax, 0);
        Registers::Low(r.ebx, 0x0004);
        Registers::Low(r.ecx, 0x4f12);
        Registers::Low(r.edx, 0x0101);
        return answer(Fine);
    case 0x15: // a floppy drive that does not know when its disk is changed
        Registers::Low(r.eax, 0x0100);
        r.eflags &= ~Registers::Carry;
        return;
    default:
        return answer(BadCommand);
    }
}

} // namespace neo3x
