// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright Andreas Horvath and the Neo98 contributors
// Adapted from Neo98's src/x86_mscdex.cpp; cd_rom.h says what was changed for neo3x,
// and when.
#include "drivers/cd_rom.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/native_cpu.h"
#include "dos/disk.h"
#include "dos/files.h"
#include "kernel/kernel.h"
#include "sound/cd_player.h"

namespace neo3x
{

namespace
{

// The word for the status of a request
enum Status : uint16_t
{
    Done = 0x0100,
    Busy = 0x0200, // it plays
    NotThere = 0x8102,
    UnknownRequest = 0x8103,
    Failed = 0x810c,
};
constexpr uint32_t MostMemory = 0x100000, LeadIn = 2 * CdTrack::SectorsInSecond; // the first sector is at 2 seconds

// The time of a sector on the CD: its byte 2 has the minutes, 1 the seconds, 0 the rest
uint32_t TimeOf(uint32_t sector)
{
    const uint32_t at = sector + LeadIn;
    return at / CdTrack::SectorsInSecond / 60 << 16 | at / CdTrack::SectorsInSecond % 60 << 8 | at % CdTrack::SectorsInSecond;
}

// By its number, or by its time
uint32_t SectorOf(bool by_time, uint32_t address)
{
    if (!by_time)
        return address;
    const uint32_t at = ((address >> 16 & 0xff) * 60 + (address >> 8 & 0xff)) * CdTrack::SectorsInSecond + (address & 0xff);
    return at - std::min(at, LeadIn);
}

uint8_t InDecimal(uint32_t value) { return uint8_t(value / 10 << 4 | value % 10); }

uint32_t EndOf(const std::vector<CdTrack> &tracks) { return tracks.empty() ? 0 : tracks.back().start + tracks.back().length; }

// The control bits of a track, and that this is about its place
uint8_t KindOf(const CdTrack &track) { return track.audio ? 0x01 : 0x41; }

} // namespace

unsigned CdRom::Drive() const
{
    unsigned drive = 0;
    while (drive < Files::DriveCount && kernel.dos.files.KindOf(drive) != Files::Kind::CdRom)
        ++drive;
    return drive;
}

std::shared_ptr<Disk> CdRom::InDrive() const
{
    std::shared_ptr<Disk> disk;
    kernel.dos.files.DiskIn(Drive(), disk);
    return disk;
}

uint8_t *CdRom::At(uint32_t pointer, uint32_t size) const
{
    const uint32_t place = (pointer >> 16) * 16 + (pointer & 0xffff);
    return place + size <= MostMemory ? kernel.guest.memory.At(place) : nullptr;
}

void CdRom::Serve(Registers &r, bool real_mode) const
{
    constexpr uint16_t Version = 0x0219, Mark = 0xadad, NoSuchFunction = 1, NoSuchDrive = 15, DriveIsEmpty = 0x1e, PrimaryDescriptor = 0x0100;
    constexpr uint32_t FirstDescriptor = 16;
    const unsigned drive = Drive(), asked = r.cx();
    const uint8_t function = r.eax & 0xff;
    if (drive == Files::DriveCount) // nobody serves this interrupt
    {
        if (function == 0x00)
            Registers::Low(r.ebx, 0);
        return;
    }
    uint16_t error = 0;
    const uint32_t buffer = FarPointer(r.es, r.bx());
    const bool is_about_drive = (function >= 0x02 && function <= 0x09) || function == 0x0e || function == 0x0f || function == 0x10;
    if (is_about_drive && asked != drive)
        error = NoSuchDrive;
    else
        switch (function)
        {
        case 0x00: // how many drives, and the first
            Registers::Low(r.eax, 0x15ff);
            Registers::Low(r.ebx, 1);
            Registers::Low(r.ecx, uint16_t(drive));
            break;
        case 0x01: // their driver, which has no place in memory
            if (uint8_t *const at = real_mode ? At(buffer, 5) : nullptr)
                std::memset(at, 0, 5);
            break;
        case 0x02: // the names of files about the copyright and the like: none
        case 0x03:
        case 0x04:
            if (uint8_t *const at = real_mode ? At(buffer, 1) : nullptr)
                *at = 0;
            error = InDrive() ? 0 : DriveIsEmpty;
            break;
        case 0x05: // a descriptor of the CD; which kind it is
            error = real_mode ? ReadData(FirstDescriptor + r.dx(), 1, buffer) : uint16_t(0);
            if (!error && real_mode)
                Registers::Low(r.eax, *At(buffer, 1));
            break;
        case 0x08: // sectors
            error = real_mode ? ReadData(FarPointer(uint16_t(r.esi), uint16_t(r.edi)), r.dx(), buffer) : uint16_t(0);
            break;
        case 0x0b:
            Registers::Low(r.ebx, Mark);
            Registers::Low(r.eax, asked == drive);
            break;
        case 0x0c:
            Registers::Low(r.ebx, Version);
            break;
        case 0x0d: // the letters of the drives
            if (uint8_t *const at = real_mode ? At(buffer, 1) : nullptr)
                *at = uint8_t(drive);
            break;
        case 0x0e:
            if (!r.bx())
                Registers::Low(r.edx, PrimaryDescriptor);
            break;
        case 0x10:
            if (uint8_t *const header = real_mode ? At(buffer, 26) : nullptr)
                Store16(header + 3, uint16_t(Request(header) | (player->cd.Now().playing ? Busy : 0)));
            break;
        default:
            error = NoSuchFunction;
        }
    if (error)
        Registers::Low(r.eax, error);
    r.eflags = error ? r.eflags | Registers::Carry : r.eflags & ~Registers::Carry;
}

uint16_t CdRom::ReadData(uint32_t first, uint32_t count, uint32_t pointer) const
{
    constexpr uint16_t IsNotReady = 21;
    const std::shared_ptr<Disk> disk = InDrive();
    uint8_t *const at = At(pointer, count * CdTrack::DataBytes);
    return disk && at && disk->ReadSectors(first, count, at) ? uint16_t(0) : IsNotReady;
}

uint16_t CdRom::Request(uint8_t *header) const
{
    constexpr unsigned ByTime = 13, First = 14, SecondValue = 18, Third = 20;
    const std::shared_ptr<Disk> disk = InDrive();
    const bool by_time = header[ByTime] != 0;
    uint8_t *const block = At(Load32(header + First), 16); // for the two that have one
    switch (header[2])
    {
    case 3:
        return block ? Ask(block, disk) : uint16_t(Failed);
    case 12:
        return block ? Command(block) : uint16_t(Failed);
    case 128: // read sectors
        return !disk ? NotThere : ReadData(SectorOf(by_time, Load32(header + Third)), Load16(header + SecondValue), Load32(header + First)) ? Failed : Done;
    case 130: // read them ahead
        return Done;
    case 131: // go to a place, which ends the music
        if (!disk)
            return NotThere;
        player->cd.Play(0, 0, {});
        return Done;
    case 132:
        return Play(disk, SectorOf(by_time, Load32(header + First)), Load32(header + SecondValue));
    case 133:
        player->cd.Stop();
        return Done;
    case 136:
        return player->cd.Resume() ? Done : Failed;
    default:
        return UnknownRequest;
    }
}

uint16_t CdRom::Play(const std::shared_ptr<Disk> &disk, uint32_t start, uint32_t count) const
{
    const std::vector<CdTrack> tracks = disk ? disk->Tracks() : std::vector<CdTrack>();
    const auto track = std::find_if(tracks.begin(), tracks.end(), [&](const CdTrack &one) { return start < one.start + one.length; });
    if (track == tracks.end() || !track->audio)
        return Failed;
    player->BeginCd();
    player->cd.Play(start, std::min(EndOf(tracks), start + std::min(count, EndOf(tracks))), [this, disk](uint32_t sector, uint8_t *at) {
        if (InDrive() != disk)
            return false;
        if (!disk->ReadSound(sector, at)) // between two tracks, or in one with data
            std::memset(at, 0, CdTrack::SectorBytes);
        return true;
    });
    return Done;
}

// The block begins with the number of a question, and gets the answer behind it.
uint16_t CdRom::Ask(uint8_t *block, const std::shared_ptr<Disk> &disk) const
{
    // The door is not locked; it reads data and sound, plays, changes the loudness, and knows places by time
    constexpr uint32_t Abilities = 0x0316, IsEmpty = 0x0800;
    const std::vector<CdTrack> tracks = disk ? disk->Tracks() : std::vector<CdTrack>();
    const CdPlayer::State state = player->cd.Now();
    switch (block[0])
    {
    case 0: // where its driver is
        Store32(block + 1, 0);
        return Done;
    case 4:
    {
        const CdPlayer::Volume volume = player->cd.HowLoud();
        const uint8_t channels[] = {0, volume.left, 1, volume.right, 2, 0, 3, 0};
        std::copy(std::begin(channels), std::end(channels), block + 1);
        return Done;
    }
    case 6:
        Store32(block + 1, Abilities | (disk ? 0 : IsEmpty));
        return Done;
    case 7: // the size of a sector, with or without its header
        Store16(block + 2, block[1] ? CdTrack::SectorBytes : CdTrack::DataBytes);
        return Done;
    default:
        break;
    }
    if (block[0] > 15 || block[0] == 2 || block[0] == 3 || block[0] == 5 || block[0] == 13)
        return UnknownRequest;
    if (tracks.empty())
        return NotThere;
    const auto track = std::find_if(tracks.begin(), tracks.end(), [&](const CdTrack &one) { return state.position < one.start + one.length; });
    switch (block[0])
    {
    case 1: // where it is
        Store32(block + 2, block[1] ? TimeOf(state.position) : state.position);
        return Done;
    case 8:
        Store32(block + 1, EndOf(tracks));
        return Done;
    case 9: // whether it is another CD: no, or yes
        block[1] = kernel.dos.files.TakeChange(Drive()) ? 0xff : 1;
        return Done;
    case 10: // the first and the last track, and the end
        block[1] = uint8_t(tracks.front().number);
        block[2] = uint8_t(tracks.back().number);
        Store32(block + 3, TimeOf(EndOf(tracks)));
        return Done;
    case 11: // where a track begins
    {
        const auto asked = std::find_if(tracks.begin(), tracks.end(), [&](const CdTrack &one) { return one.number == block[1]; });
        if (asked == tracks.end())
            return Failed;
        Store32(block + 2, TimeOf(asked->start));
        block[6] = KindOf(*asked);
        return Done;
    }
    case 12: // the track that is played, and the time in it and on the CD
    {
        const CdTrack &now = track == tracks.end() ? tracks.back() : *track;
        const uint32_t inside = state.position - std::min(state.position, now.start), time = TimeOf(state.position);
        const uint8_t answer[] = {KindOf(now), InDecimal(now.number), 1, uint8_t(inside / CdTrack::SectorsInSecond / 60), uint8_t(inside / CdTrack::SectorsInSecond % 60),
                                  uint8_t(inside % CdTrack::SectorsInSecond), 0, uint8_t(time >> 16), uint8_t(time >> 8), uint8_t(time)};
        std::copy(std::begin(answer), std::end(answer), block + 1);
        return Done;
    }
    case 15: // whether it waits; from where to where it goes on then
        Store16(block + 1, state.paused);
        Store32(block + 3, TimeOf(state.paused ? state.position : state.start));
        Store32(block + 7, TimeOf(state.end));
        return Done;
    default: // 14, the number of the CD in shops
        return NotThere;
    }
}

uint16_t CdRom::Command(const uint8_t *block) const
{
    switch (block[0])
    {
    case 0: // the door: opened, locked, closed. The user has the CDs.
    case 1:
    case 5:
        return Done;
    case 2: // start again
        player->cd.Play(0, 0, {});
        return Done;
    case 3: // which channel goes to each side is always the same; how loud each is
        player->cd.SetVolume({block[2], block[4]});
        return Done;
    default:
        return UnknownRequest;
    }
}

} // namespace neo3x
