// SPDX-License-Identifier: GPL-2.0-or-later
// Programs that read a disk sector by sector: INT 25h and 26h of DOS, and INT 13h of
// the BIOS. Only the image of a floppy has sectors; folders have files.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/native_cpu.h"
#include "dos/disk.h"
#include "dos/dos.h"
#include "dos/files.h"

namespace neo3x
{

bool Dos::CopySectors(const Disk &disk, uint32_t first, uint32_t count, uint32_t pointer) const
{
    std::vector<uint8_t> all(size_t(count) * disk.Shape().sector_size);
    if (!disk.ReadSectors(first, count, all.data()))
        return false;
    uint32_t done = 0;
    for (uint32_t selector = Selector(pointer), offset = pointer & 0xffff; done < all.size(); selector += 8, offset = 0)
    {
        const uint32_t size = std::min(uint32_t(all.size()) - done, 0x10000 - offset);
        uint8_t *const at = guest.At(FarPointer(uint16_t(selector), uint16_t(offset)), size);
        if (!at)
            return false;
        std::copy_n(&all[done], size, at);
        done += size;
    }
    return true;
}

// CX sectors from DX on, to DS:BX; or, with CX = FFFFh, as a packet at DS:BX says
uint16_t Dos::Sectors(const Registers &r, bool write) const
{
    constexpr uint16_t UnknownUnit = 0x0201, NotThere = 0x0408, IsProtected = 0x0300, IsNotReady = 0x8002;
    constexpr unsigned PacketSize = 10;
    const unsigned drive = r.eax & 0xff;
    std::shared_ptr<Disk> disk;
    if (const DosError error = files.DiskIn(drive, disk))
        return error == NotReady ? IsNotReady : UnknownUnit;
    if (files.KindOf(drive) != Files::Kind::Floppy) // there are only files, or MSCDEX has it
        return files.KindOf(drive) == Files::Kind::CdRom ? uint16_t(0x0207) : IsNotReady;
    if (write)
        return IsProtected;
    uint32_t first = r.dx(), count = r.cx(), pointer = FarPointer(r.ds, r.bx());
    if (count == 0xffff)
    {
        const uint8_t *const packet = guest.At(pointer, PacketSize);
        if (!packet)
            return NotThere;
        first = Load32(packet);
        count = Load16(packet + 4);
        pointer = Load32(packet + 6);
    }
    return CopySectors(*disk, first, count, pointer) ? uint16_t(0) : NotThere;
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
    case 0x02: // read, and look whether it can be read
    case 0x04:
    {
        if (!is_in)
            return answer(TimedOut);
        const uint32_t first = (uint32_t(track) * shape.heads + side) * shape.track_sectors + sector - 1;
        const bool good = sector && sector <= shape.track_sectors && side < shape.heads &&
                          (function == 0x04 || CopySectors(*disk, first, count, FarPointer(r.es, r.bx())));
        return answer(good ? Fine : NoSuchSector);
    }
    case 0x03: // write, and format
    case 0x05:
        return answer(is_in ? IsProtected : TimedOut);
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
