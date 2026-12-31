// SPDX-License-Identifier: GPL-2.0-or-later
// docs/DRIVERS.md, "Sound", describes the messages.
#include "drivers/wave.h"
#include <cstdint>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "drivers/devices.h"
#include "drivers/drivers.h"
#include "drivers/sound_client.h"
#include "kernel/kernel.h"
#include "sound/format.h"

namespace neo3x
{

namespace
{

enum Message : uint16_t
{
    CountDevices = 3, Capabilities, OpenDevice, CloseDevice, Prepare, Unprepare, WriteBlock, Pause, Restart, Reset, GetPosition,
    GetPitch, SetPitch, GetVolume, SetVolume, GetRate, SetRate, BreakLoop
};
enum Told : uint16_t
{
    Opened = 0x3bb, Closed, Done
};
std::vector<uint8_t> TellCapabilities()
{
    constexpr unsigned Support = 44, Size = 48;
    constexpr uint32_t Volume = 4, LeftAndRightVolume = 8;
    std::vector<uint8_t> all = WaveCapabilities(Size);
    Store32(&all[Support], Volume | LeftAndRightVolume);
    return all;
}

} // namespace

WaveOut::WaveOut(Drivers &owner, const Devices &devices) : player(devices.player), drivers(owner) {}

uint32_t WaveOut::Message(uint16_t message, uint32_t first, uint32_t second)
{
    const Guest &guest = drivers.kernel.guest;
    switch (message)
    {
    case CountDevices:
        return 1;
    case Capabilities:
        return GiveCapabilities(guest, first, TellCapabilities(), second);
    case OpenDevice:
        return Open(first, second);
    // The device's own: programs ask for it and change it without opening the device.
    case GetVolume:
        if (uint8_t *const place = guest.At(first, 4))
            Store32(place, volume);
        return 0;
    case SetVolume:
        volume = first;
        player->SetVolume(uint16_t(volume), uint16_t(volume >> 16));
        return 0;
    default:
        break;
    }
    if (!client.open)
        return message >= CloseDevice && message <= BreakLoop ? SoundInvalidHandle : SoundNotSupported;
    switch (message)
    {
    case CloseDevice:
        if (!blocks.empty())
            return SoundStillPlaying;
        client.open = false;
        client.Tell(drivers, Closed, 0, false);
        return 0;
    case WriteBlock:
        return Write(first);
    case Pause:
    case Restart:
        player->Pause(message == Pause);
        return 0;
    case Reset:
        player->Reset();
        while (!blocks.empty())
            EndFirst(false);
        return 0;
    case GetPosition:
        return TellSoundPosition(guest, first, player->Position(), format);
    case BreakLoop:
        player->BreakLoop();
        return 0;
    default: // Prepare and Unprepare among them: MMSYSTEM does it then
        return SoundNotSupported;
    }
}

uint32_t WaveOut::Open(uint32_t place, uint32_t flags)
{
    SoundFormat wanted;
    const uint32_t error = client.OpenWave(drivers.kernel.guest, place, flags, wanted);
    if (error || flags & OnlyAskForFormat)
        return error;
    format = wanted;
    player->Open(format);
    client.Tell(drivers, Opened, 0, false);
    return 0;
}

uint32_t WaveOut::Write(uint32_t place)
{
    const Guest &guest = drivers.kernel.guest;
    if (const uint32_t error = wave_header::Queue(guest, place))
        return error;
    blocks.push_back(place);
    const uint8_t *const block = guest.At(place, wave_header::Size);
    const uint32_t flags = Load32(block + wave_header::Flags);
    player->Add({SoundBytes(guest, Load32(block + wave_header::Data), Load32(block + wave_header::Length)), (flags & wave_header::BeginsLoop) != 0,
                 (flags & wave_header::EndsLoop) != 0, Load32(block + wave_header::Loops)});
    return 0;
}

void WaveOut::Run()
{
    for (unsigned left = player->TakeFinished(); left && !blocks.empty(); --left)
        EndFirst(true);
}

void WaveOut::EndFirst(bool interrupting)
{
    const uint32_t place = blocks.front();
    blocks.pop_front();
    wave_header::End(drivers.kernel.guest, place);
    client.Tell(drivers, Done, place, interrupting);
}

} // namespace neo3x
