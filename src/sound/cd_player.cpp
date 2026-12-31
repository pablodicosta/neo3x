// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright Andreas Horvath and the Neo98 contributors
// Adapted from Neo98's src/cd_audio.cpp; cd_player.h says what was changed for neo3x,
// and when.
#include "sound/cd_player.h"
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <utility>
#include "cpu/bytes.h"

namespace neo3x
{

void CdPlayer::Play(uint32_t start, uint32_t end, Reader reader)
{
    const std::lock_guard lock(mutex);
    read = std::move(reader);
    state = {start < end, false, start, end, start};
    frame = 0;
}

void CdPlayer::Stop()
{
    const std::lock_guard lock(mutex);
    state.paused = std::exchange(state.playing, false);
}

bool CdPlayer::Resume()
{
    const std::lock_guard lock(mutex);
    if (!state.paused)
        return false;
    state.playing = std::exchange(state.paused, false);
    return true;
}

CdPlayer::State CdPlayer::Now() const
{
    const std::lock_guard lock(mutex);
    return state;
}

void CdPlayer::SetVolume(Volume now)
{
    const std::lock_guard lock(mutex);
    volume = now;
}

CdPlayer::Volume CdPlayer::HowLoud() const
{
    const std::lock_guard lock(mutex);
    return volume;
}

void CdPlayer::Add(int32_t *frames, size_t count)
{
    constexpr int Full = 0xff;
    const std::lock_guard lock(mutex);
    for (size_t i = 0; i < count && state.playing; ++i)
    {
        if (!frame && !read(state.position, sector.data()))
        {
            state.playing = false;
            break;
        }
        const uint8_t *const at = &sector[size_t(frame) * 4];
        frames[i * 2] += int16_t(Load16(at)) * volume.left / Full;
        frames[i * 2 + 1] += int16_t(Load16(at + 2)) * volume.right / Full;
        if (++frame < FramesInSector)
            continue;
        frame = 0;
        state.playing = ++state.position < state.end;
    }
}

} // namespace neo3x
