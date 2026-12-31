// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/player.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>
#include "cpu/bytes.h"
#include "sound/format.h"

namespace neo3x
{

void Player::Open(const SoundFormat &samples)
{
    Reset();
    Begin();
    const std::lock_guard lock(mutex);
    format = samples;
}

void Player::Begin()
{
    const std::lock_guard lock(mutex);
    has_begun = true;
    begun.notify_all();
}

void Player::AwaitFirst()
{
    std::unique_lock lock(mutex);
    begun.wait(lock, [this] { return has_begun; });
}

void Player::Add(Block block)
{
    const std::lock_guard lock(mutex);
    // Without half a sample at the end
    block.data.resize(block.data.size() / format.FrameBytes() * format.FrameBytes());
    blocks.push_back(std::move(block));
}

void Player::Pause(bool now)
{
    const std::lock_guard lock(mutex);
    paused = now;
}

void Player::BreakLoop()
{
    const std::lock_guard lock(mutex);
    times_left = 1;
}

void Player::Reset()
{
    const std::lock_guard lock(mutex);
    blocks.clear();
    playing = offset = 0;
    times_left = 1;
    looping = paused = has_here = has_next = false;
    phase = finished = finishing = 0;
    taken = taken_before = 0;
}

void Player::SetVolume(uint16_t left, uint16_t right)
{
    const std::lock_guard lock(mutex);
    volume = {float(left) / 0xffff, float(right) / 0xffff};
}

void Player::SetMidiVolume(uint16_t left, uint16_t right)
{
    const std::lock_guard lock(mutex);
    midi_volume = {float(left) / 0xffff, float(right) / 0xffff};
}

void Player::BeginMidi()
{
    Begin();
    const std::lock_guard lock(mutex);
    synth.Reset();
}

void Player::PlayMidi(uint32_t message)
{
    const std::lock_guard lock(mutex);
    synth.Short(message);
}

void Player::PlayMidi(const std::vector<uint8_t> &message)
{
    const std::lock_guard lock(mutex);
    synth.Long(message);
}

void Player::EndMidi()
{
    const std::lock_guard lock(mutex);
    synth.AllNotesOff();
}

unsigned Player::TakeFinished()
{
    const std::lock_guard lock(mutex);
    return std::exchange(finished, 0);
}

uint64_t Player::Position() const
{
    const std::lock_guard lock(mutex);
    if (paused)
        return taken;
    // What was mixed last is heard bit by bit until it is time for the next.
    const std::chrono::duration<double> since = Clock::now() - mixed_at;
    const auto heard = uint64_t(std::max(since.count(), 0.0) * format.rate) * format.FrameBytes();
    return std::min(taken, taken_before + heard);
}

void Player::Notify(std::function<void()> function)
{
    const std::lock_guard lock(mutex);
    on_finished = std::move(function);
}

Player::Frame Player::FrameAt(const uint8_t *bytes) const
{
    const auto sample = [&](unsigned channel) {
        return format.bits == 8 ? float(bytes[channel] - 128) * 256 : float(int16_t(Load16(bytes + size_t(channel) * 2)));
    };
    return {sample(0), sample(format.channels - 1)};
}

// The next sample of the source. The blocks of a loop stay until it is played for
// the last time; all others are finished when they have been taken.
bool Player::Take(Frame &frame)
{
    while (playing < blocks.size())
    {
        const Block &block = blocks[playing];
        if (offset == 0 && block.begins_loop && !looping)
        {
            looping = true;
            times_left = block.data.empty() ? 1 : std::max(block.times, 1u);
        }
        const bool any = offset < block.data.size();
        if (any)
        {
            frame = FrameAt(&block.data[offset]);
            offset += format.FrameBytes();
            taken += format.FrameBytes();
        }
        if (offset >= block.data.size())
            EndBlock();
        if (any)
            return true;
    }
    return false;
}

void Player::EndBlock()
{
    offset = 0;
    const bool ends_loop = looping && blocks[playing].ends_loop, once_more = looping && times_left > 1;
    if (ends_loop && once_more)
    {
        --times_left;
        playing = 0;
        return;
    }
    if (ends_loop)
        looping = false;
    if (once_more)
    {
        ++playing;
        return;
    }
    // Also those before it, if the loop was broken after them
    finishing += unsigned(playing + 1);
    blocks.erase(blocks.begin(), blocks.begin() + ptrdiff_t(playing + 1));
    playing = 0;
}

void Player::Beep()
{
    Begin();
    const std::lock_guard lock(mutex);
    beep_left = Rate / 10; // the original counts in a loop: the faster the PC, the shorter
}

float Player::NextOfBeep()
{
    constexpr float Loudness = 5000;
    constexpr double Pitch = 1193182.0 / 1594; // the PC's clock and what the original divides it by
    if (!beep_left)
        return 0;
    --beep_left;
    beep_phase += uint32_t(Pitch / Rate * 0x1p32);
    return beep_phase < 0x80000000 ? Loudness : -Loudness;
}

// One for the host: between two samples of the source
Player::Frame Player::NextFrame()
{
    if (paused)
        return {};
    if (!has_here)
    {
        has_here = Take(here);
        phase = 0;
    }
    if (has_here && !has_next)
        has_next = Take(next);
    if (!has_here)
        return {};
    const float part = has_next ? float(phase) / Rate : 0;
    const Frame heard = {here.left + (next.left - here.left) * part, here.right + (next.right - here.right) * part};
    for (phase += format.rate; phase >= Rate && has_here; phase -= Rate)
    {
        has_here = has_next;
        here = next;
        has_next = has_here && Take(next);
    }
    return heard;
}

void Player::Mix(int16_t *frames, size_t count)
{
    const auto whole = [](float value) { return int16_t(std::clamp(std::lround(value), -32768L, 32767L)); };
    std::function<void()> tell;
    {
        const std::lock_guard lock(mutex);
        if (finishing)
            tell = on_finished;
        finished += std::exchange(finishing, 0);
        taken_before = taken;
        mixed_at = Clock::now();
        notes.assign(count * Channels, 0);
        synth.Add(notes.data(), count);
        from_cd.assign(count * Channels, 0);
        cd.Add(from_cd.data(), count);
        for (size_t i = 0; i < count; ++i)
        {
            const Frame heard = NextFrame();
            const float beep = NextOfBeep();
            frames[i * 2] = whole(heard.left * volume.left + float(notes[i * 2]) * midi_volume.left + float(from_cd[i * 2]) + beep);
            frames[i * 2 + 1] = whole(heard.right * volume.right + float(notes[i * 2 + 1]) * midi_volume.right + float(from_cd[i * 2 + 1]) + beep);
        }
    }
    if (tell)
        tell();
}

} // namespace neo3x
