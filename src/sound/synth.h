// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright Andreas Horvath and the Neo98 contributors
// Adapted from Neo98's src/sound_synth.h and .cpp; changed for neo3x on 2026-12-31:
// neo3x's names and layout, tables that are calculated, and it adds its sound to
// that of others.
//
// A synthesizer for MIDI, without samples of instruments: each note is a square, a
// triangle or a noise with an envelope, after the family of its instrument in
// General MIDI. That is enough to hear the music, but not to sound like it.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace neo3x
{

class Synth
{
  public:
    static constexpr unsigned Voices = 32, Channels = 16;

    // Status and up to two bytes, the first one lowest
    void Short(uint32_t message);
    // A block that begins with F0h: the reset of General MIDI, and the volume of all
    void Long(const std::vector<uint8_t> &message);
    void Reset();
    void AllNotesOff();
    // Adds the next frames, left and right.
    void Add(int32_t *frames, size_t count);

  private:
    enum class Wave : uint8_t
    {
        Square,
        Triangle,
        Noise
    };
    enum class Stage : uint8_t
    {
        Attack,
        Decay,
        Sustain,
        Release
    };
    struct Voice
    {
        bool used = false, held = false;
        unsigned channel = 0, key = 0, velocity = 0, age = 0;
        Wave wave = Wave::Square;
        Stage stage = Stage::Attack;
        uint32_t phase = 0, step = 0, noise = 1;
        // The level goes from 0 to FullLevel; the others are its steps for a frame.
        unsigned level = 0, attack = 0, decay = 0, sustain = 0, release = 0;
    };
    struct Channel
    {
        unsigned program = 0, volume = 100, expression = 127, pan = 64;
        unsigned bend = 0x2000;
        bool sustains = false;
    };
    struct Percussion;
    static Percussion PercussionOf(unsigned key);
    static unsigned LevelStep(unsigned milliseconds);
    static uint32_t StepOf(double key);
    uint32_t StepOf(const Channel &channel, unsigned key) const;
    void NoteOn(unsigned channel, unsigned key, unsigned velocity);
    void NoteOff(unsigned channel, unsigned key);
    void Control(unsigned channel, unsigned number, unsigned value);
    void Release(unsigned channel, bool also_held);
    void Retune(unsigned channel);
    bool IsPercussion(unsigned channel) const { return channel == 9 || (channel == 15 && base_level); }
    static bool NextLevel(Voice &voice);
    static int NextSample(Voice &voice);

    std::array<Voice, Voices> voices;
    std::array<Channel, Channels> channels;
    unsigned volume = 0x4000, clock = 0;
    // The MIDI Mapper gives a small device the simple version of a tune: channels 13
    // to 16, with the drums on the last one. General MIDI has them on 10.
    bool base_level = true;
};

} // namespace neo3x
