// SPDX-License-Identifier: GPL-2.0-or-later
// All that is heard: it takes blocks of sound samples and makes one sound of
// them for the host, which asks for it from a thread of its own.
#pragma once
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <vector>
#include "sound/cd_player.h"
#include "sound/format.h"
#include "sound/synth.h"

namespace neo3x
{

class Player
{
  public:
    // What Mix makes: 16 bits, left and right
    static constexpr unsigned Rate = 44100, Channels = 2;

    struct Block
    {
        std::vector<uint8_t> data;
        bool begins_loop = false, ends_loop = false;
        unsigned times = 1; // how often the loop that it begins is played
    };

    void Open(const SoundFormat &samples);
    // MIDI, which the synthesizer plays at once
    void BeginMidi();
    void PlayMidi(uint32_t message);
    void PlayMidi(const std::vector<uint8_t> &message);
    void EndMidi();
    void SetMidiVolume(uint16_t left, uint16_t right);
    // The CD-ROM drive has its own way to play. Before it does so for the first time:
    void BeginCd() { Begin(); }
    CdPlayer cd;
    // The PC's speaker, as the original's driver beeps
    void Beep();
    // The host's: waits until something is to be heard for the first time.
    void AwaitFirst();
    void Add(Block block);
    void Pause(bool now);
    // Ends the loop after this time.
    void BreakLoop();
    // Forgets all blocks; the position is 0 again, and nothing is paused.
    void Reset();
    void SetVolume(uint16_t left, uint16_t right);
    // The blocks that have been played since the last question
    unsigned TakeFinished();
    // Bytes since Open or Reset, as they are heard
    uint64_t Position() const;

    // The host's: the next frames, silence if there is nothing to play
    void Mix(int16_t *frames, size_t count);
    // Called in the host's thread when a block is finished
    void Notify(std::function<void()> function);

  private:
    using Clock = std::chrono::steady_clock;
    struct Frame
    {
        float left = 0, right = 0;
    };
    void Begin();
    bool Take(Frame &frame);
    Frame NextFrame();
    float NextOfBeep();
    void EndBlock();
    Frame FrameAt(const uint8_t *bytes) const;

    mutable std::mutex mutex;
    std::condition_variable begun;
    bool has_begun = false;
    SoundFormat format;
    std::deque<Block> blocks;
    size_t playing = 0, offset = 0; // the block, and the byte in it
    bool looping = false, paused = false;
    unsigned times_left = 1;
    // Between two samples of the source, for a rate that is not the host's
    Frame here, next;
    bool has_here = false, has_next = false;
    unsigned phase = 0; // in parts of Rate
    struct Volume
    {
        float left = 1, right = 1;
    } volume, midi_volume;
    Synth synth;
    unsigned beep_left = 0; // frames
    uint32_t beep_phase = 0;
    std::vector<int32_t> notes, from_cd; // what they make for one Mix
    // Blocks: those that have been heard, and those that are when the last Mix has been
    unsigned finished = 0, finishing = 0;
    uint64_t taken = 0, taken_before = 0; // bytes, and those before the last Mix
    Clock::time_point mixed_at;
    std::function<void()> on_finished;
};

} // namespace neo3x
