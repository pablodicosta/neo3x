// SPDX-License-Identifier: GPL-2.0-or-later
// docs/DRIVERS.md, "Sound", describes the messages.
#include "drivers/midi.h"
#include <cstdint>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "drivers/drivers.h"
#include "drivers/sound_client.h"
#include "kernel/kernel.h"
#include "sound/synth.h"

namespace neo3x
{

namespace
{

enum Message : uint16_t
{
    CountDevices = 1, Capabilities, OpenDevice, CloseDevice, Prepare, Unprepare, Data, LongData, Reset, GetVolume, SetVolume
};
enum Told : uint16_t
{
    Opened = 0x3c7, Closed, Done
};
constexpr uint32_t MidiNotPrepared = 64;
// A MIDIHDR
namespace header
{
constexpr unsigned Data = 0, Length = 4, Flags = 16, Size = 28;
constexpr uint32_t IsDone = 1, IsPrepared = 2, IsQueued = 4;
} // namespace header

std::vector<uint8_t> TellCapabilities()
{
    constexpr unsigned Technology = 38, VoiceCount = 40, NoteCount = 42, ChannelMask = 44, Support = 46, Size = 50;
    constexpr uint16_t SquareWaves = 3, AllChannels = 0xffff;
    constexpr uint32_t Volume = 1, LeftAndRightVolume = 2;
    // The device that the MIDI Mapper wants, as Setup leaves its settings. With any
    // other name nothing plays until the user has changed them.
    std::vector<uint8_t> all = SoundCapabilities("Ad Lib", Size);
    Store16(&all[Technology], SquareWaves);
    Store16(&all[VoiceCount], Synth::Voices);
    Store16(&all[NoteCount], Synth::Voices);
    Store16(&all[ChannelMask], AllChannels);
    Store32(&all[Support], Volume | LeftAndRightVolume);
    return all;
}

} // namespace

uint32_t MidiOut::Message(uint16_t message, uint32_t first, uint32_t second)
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
        player->SetMidiVolume(uint16_t(volume), uint16_t(volume >> 16));
        return 0;
    default:
        break;
    }
    if (!client.open)
        return message >= CloseDevice && message <= SetVolume ? SoundInvalidHandle : SoundNotSupported;
    switch (message)
    {
    case CloseDevice:
        client.open = false;
        player->EndMidi();
        client.Tell(drivers, Closed, 0, false);
        return 0;
    case Data:
        player->PlayMidi(first);
        return 0;
    case LongData:
        return PlayBlock(first);
    case Reset:
        player->EndMidi();
        return 0;
    default: // Prepare and Unprepare among them: MMSYSTEM does it then
        return SoundNotSupported;
    }
}

uint32_t MidiOut::Open(uint32_t place, uint32_t flags)
{
    const uint8_t *const wish = drivers.kernel.guest.At(place, 10);
    if (!wish)
        return SoundInvalidParameter;
    if (client.open)
        return SoundAllocated;
    client = {true, Load16(wish), Load32(wish + 2), Load32(wish + 6), uint16_t(flags >> 16)};
    player->BeginMidi();
    client.Tell(drivers, Opened, 0, false);
    return 0;
}

uint32_t MidiOut::PlayBlock(uint32_t place) const
{
    const Guest &guest = drivers.kernel.guest;
    uint8_t *const block = guest.At(place, header::Size);
    if (!block)
        return SoundInvalidParameter;
    const uint32_t flags = Load32(block + header::Flags);
    if (!(flags & header::IsPrepared))
        return MidiNotPrepared;
    player->PlayMidi(SoundBytes(guest, Load32(block + header::Data), Load32(block + header::Length)));
    Store32(block + header::Flags, (flags & ~header::IsQueued) | header::IsDone);
    client.Tell(drivers, Done, place, false);
    return 0;
}

} // namespace neo3x
