// SPDX-License-Identifier: GPL-2.0-or-later
#include "drivers/sound_client.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "drivers/drivers.h"
#include "sound/format.h"

namespace neo3x
{

void SoundClient::Tell(const Drivers &drivers, uint16_t message, uint32_t block, bool interrupting) const
{
    if (how)
        drivers.TellOfSound({uint16_t(told >> 16), uint16_t(told), how, device, message, uint16_t(user >> 16), uint16_t(user), uint16_t(block >> 16),
                             uint16_t(block), 0, 0},
                            interrupting);
}

uint32_t SoundClient::OpenWave(const Guest &guest, uint32_t place, uint32_t flags, SoundFormat &format)
{
    constexpr uint16_t Samples = 1; // not packed
    constexpr unsigned LeastRate = 4000, MostRate = 48000;
    const uint8_t *const wish = guest.At(place, 14);
    const uint8_t *const samples = wish ? guest.At(Load32(wish + 2), 16) : nullptr;
    if (!samples)
        return SoundInvalidParameter;
    format = {Load32(samples + 4), Load16(samples + 2), Load16(samples + 14)};
    if (Load16(samples) != Samples || format.channels < 1 || format.channels > 2 || (format.bits != 8 && format.bits != 16) ||
        format.rate < LeastRate || format.rate > MostRate)
        return SoundBadFormat;
    if (flags & OnlyAskForFormat)
        return 0;
    if (open)
        return SoundAllocated;
    *this = {true, Load16(wish), Load32(wish + 6), Load32(wish + 10), uint16_t(flags >> 16)};
    return 0;
}

uint32_t wave_header::Queue(const Guest &guest, uint32_t place)
{
    uint8_t *const block = guest.At(place, Size);
    if (!block)
        return SoundInvalidParameter;
    const uint32_t flags = Load32(block + Flags);
    if (!(flags & IsPrepared))
        return SoundNotPrepared;
    Store32(block + Flags, (flags & ~IsDone) | IsQueued);
    return 0;
}

void wave_header::End(const Guest &guest, uint32_t place)
{
    if (uint8_t *const block = guest.At(place, Size))
        Store32(block + Flags, (Load32(block + Flags) & ~IsQueued) | IsDone);
}

namespace
{

// Calls `use` for the parts of a block that lie in one segment each, until the
// block ends or a part is not there.
void ForEachPart(const Guest &guest, uint32_t place, uint32_t from, uint32_t length, const std::function<void(uint8_t *, uint32_t)> &use)
{
    constexpr uint32_t SegmentSize = 0x10000, SelectorDistance = 8 << 16;
    const uint32_t start = (place & 0xffff) + from;
    place = (place & 0xffff0000) + start / SegmentSize * SelectorDistance + start % SegmentSize;
    while (length)
    {
        const uint32_t part = std::min(length, SegmentSize - (place & 0xffff));
        uint8_t *const at = guest.At(place, part);
        if (!at)
            return;
        use(at, part);
        length -= part;
        place = (place & 0xffff0000) + SelectorDistance;
    }
}

} // namespace

std::vector<uint8_t> SoundBytes(const Guest &guest, uint32_t place, uint32_t length)
{
    std::vector<uint8_t> bytes;
    ForEachPart(guest, place, 0, length, [&](const uint8_t *at, uint32_t count) { bytes.insert(bytes.end(), at, at + count); });
    return bytes;
}

void PutSoundBytes(const Guest &guest, uint32_t place, uint32_t from, const uint8_t *bytes, uint32_t count)
{
    ForEachPart(guest, place, from, count, [&](uint8_t *at, uint32_t part) {
        std::copy_n(bytes, part, at);
        bytes += part;
    });
}

uint32_t TellSoundPosition(const Guest &guest, uint32_t place, uint64_t bytes, const SoundFormat &format)
{
    constexpr uint16_t InSamples = 2, InBytes = 4;
    uint8_t *const time = guest.At(place, 6);
    if (!time)
        return SoundInvalidParameter;
    if (Load16(time) != InBytes)
        Store16(time, InSamples); // also for milliseconds, as the original's drivers do
    Store32(time + 2, uint32_t(Load16(time) == InBytes ? bytes : bytes / format.FrameBytes()));
    return 0;
}

std::vector<uint8_t> SoundCapabilities(std::string_view name, size_t size)
{
    constexpr uint16_t Version = 0x0100, Unknown = 0xffff; // no number from Microsoft
    std::vector<uint8_t> all(size);
    Store16(all.data(), Unknown);
    Store16(all.data() + 2, Unknown);
    Store16(all.data() + 4, Version);
    std::copy(name.begin(), name.end(), all.begin() + 6);
    return all;
}

std::vector<uint8_t> WaveCapabilities(size_t size)
{
    constexpr unsigned Formats = 38, ChannelCount = 42;
    constexpr uint32_t AllFormats = 0xfff; // 11, 22 and 44 kHz, 8 and 16 bits, one and two channels
    std::vector<uint8_t> all = SoundCapabilities("neo3x sound", size);
    Store32(&all[Formats], AllFormats);
    Store16(&all[ChannelCount], 2);
    return all;
}

uint32_t GiveCapabilities(const Guest &guest, uint32_t place, const std::vector<uint8_t> &all, uint32_t size)
{
    size = std::min(size, uint32_t(all.size()));
    uint8_t *const to = guest.At(place, size);
    if (!to)
        return SoundInvalidParameter;
    std::copy_n(all.begin(), size, to);
    return 0;
}

} // namespace neo3x
