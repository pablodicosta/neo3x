// SPDX-License-Identifier: GPL-2.0-or-later
// docs/DRIVERS.md, "Sound", describes the messages.
#include "drivers/wave_in.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/guest.h"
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
    CountDevices = 50, Capabilities, OpenDevice, CloseDevice, Prepare, Unprepare, AddBuffer, StartNow, StopNow, Reset, GetPosition
};
enum Told : uint16_t
{
    Opened = 0x3be, Closed, Data
};

} // namespace

uint32_t WaveIn::Message(uint16_t message, uint32_t first, uint32_t second)
{
    const Guest &guest = drivers.kernel.guest;
    switch (message)
    {
    case CountDevices:
        return 1;
    case Capabilities:
        return GiveCapabilities(guest, first, WaveCapabilities(44), second);
    case OpenDevice:
        return Open(first, second);
    default:
        break;
    }
    if (!client.open)
        return message >= CloseDevice && message <= GetPosition ? SoundInvalidHandle : SoundNotSupported;
    switch (message)
    {
    case CloseDevice:
        if (!buffers.empty())
            return SoundStillPlaying;
        Stop();
        client.open = false;
        client.Tell(drivers, Closed, 0, false);
        return 0;
    case AddBuffer:
        if (const uint32_t error = wave_header::Queue(guest, first))
            return error;
        buffers.push_back(first);
        return 0;
    case StartNow:
        if (!recording)
            recorder->Start(format);
        recording = true;
        return 0;
    case StopNow: // gives back the one that is being filled; the others stay
        if (recording && !buffers.empty())
        {
            Run(false);
            if (!buffers.empty())
                EndFirst(false);
        }
        Stop();
        return 0;
    case Reset:
        Run(false);
        Stop();
        while (!buffers.empty())
            EndFirst(false);
        position = 0;
        return 0;
    case GetPosition:
        return TellSoundPosition(guest, first, position, format);
    default: // Prepare and Unprepare among them: MMSYSTEM does it then
        return SoundNotSupported;
    }
}

uint32_t WaveIn::Open(uint32_t place, uint32_t flags)
{
    SoundFormat wanted;
    const uint32_t error = client.OpenWave(drivers.kernel.guest, place, flags, wanted);
    if (error || flags & OnlyAskForFormat)
        return error;
    format = wanted;
    position = filled = 0;
    client.Tell(drivers, Opened, 0, false);
    return 0;
}

void WaveIn::Stop()
{
    if (recording)
        recorder->Stop();
    recording = false;
}

void WaveIn::Run(bool interrupting)
{
    if (!recording)
        return;
    const Guest &guest = drivers.kernel.guest;
    const std::vector<uint8_t> heard = recorder->Take();
    position += heard.size();
    // What comes while there is no buffer is lost.
    for (size_t at = 0; at < heard.size() && !buffers.empty();)
    {
        const uint8_t *const block = guest.At(buffers.front(), wave_header::Size);
        const uint32_t length = block ? Load32(block + wave_header::Length) : 0;
        const auto piece = uint32_t(std::min<size_t>(length - std::min(filled, length), heard.size() - at));
        PutSoundBytes(guest, block ? Load32(block + wave_header::Data) : 0, filled, &heard[at], piece);
        filled += piece;
        at += piece;
        if (filled >= length)
            EndFirst(interrupting);
    }
}

void WaveIn::EndFirst(bool interrupting)
{
    const uint32_t place = buffers.front();
    buffers.pop_front();
    if (uint8_t *const block = drivers.kernel.guest.At(place, wave_header::Size))
        Store32(block + wave_header::Recorded, filled);
    filled = 0;
    wave_header::End(drivers.kernel.guest, place);
    client.Tell(drivers, Data, place, interrupting);
}

} // namespace neo3x
