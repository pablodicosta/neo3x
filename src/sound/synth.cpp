// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright Andreas Horvath and the Neo98 contributors
// Adapted from Neo98's src/sound_synth.cpp; changed for neo3x on 2026-12-31: see synth.h.
#include "sound/synth.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "sound/player.h"

namespace neo3x
{

namespace
{

constexpr unsigned FullLevel = 0x10000, MostVolume = 0x4000, NoBend = 0x2000, FirstOfBaseLevel = 12;
constexpr double BendRange = 2; // half tones, as General MIDI begins
// How loud one voice may be, so that several fit
constexpr unsigned VoiceGain = 6000;

} // namespace

struct Synth::Percussion
{
    Wave wave;
    uint32_t step;
    unsigned milliseconds;
};

// Key 69 is 440 Hz; a wave is a whole turn of 32 bits.
uint32_t Synth::StepOf(double key) { return uint32_t(std::lround(440 * std::exp2((key - 69) / 12) * 0x1p32 / Player::Rate)); }

uint32_t Synth::StepOf(const Channel &channel, unsigned key) const
{
    return StepOf(key + (double(channel.bend) - NoBend) / NoBend * BendRange);
}

unsigned Synth::LevelStep(unsigned milliseconds)
{
    const unsigned frames = milliseconds * Player::Rate / 1000;
    return std::max(FullLevel / std::max(frames, 1u), 1u);
}

// On this channel a key is an instrument.
Synth::Percussion Synth::PercussionOf(unsigned key)
{
    if (key <= 36) // bass drums
        return {Wave::Triangle, StepOf(28.0), 160};
    switch (key)
    {
    case 37: // rim
        return {Wave::Noise, 0x40000000, 70};
    case 38: // snares
    case 40:
        return {Wave::Noise, 0x40000000, 170};
    case 39: // hands
        return {Wave::Noise, 0x30000000, 200};
    case 42: // closed hi-hats
    case 44:
        return {Wave::Noise, 0x70000000, 60};
    case 46: // the open one
        return {Wave::Noise, 0x70000000, 320};
    case 49: // cymbals
    case 52:
    case 55:
    case 57:
    case 59:
        return {Wave::Noise, 0x60000000, 700};
    default:
        break;
    }
    if (key >= 41 && key <= 50) // toms
        return {Wave::Triangle, StepOf(key - 5.0), 240};
    if (key >= 60 && key <= 69) // bongos and congas
        return {Wave::Triangle, StepOf(60.0), 130};
    return {Wave::Noise, 0x50000000, 130};
}

void Synth::Reset()
{
    voices.fill({});
    channels.fill({});
    volume = MostVolume;
    clock = 0;
    base_level = true;
}

void Synth::AllNotesOff()
{
    for (unsigned channel = 0; channel < Channels; ++channel)
        Release(channel, true);
}

void Synth::Release(unsigned channel, bool also_held)
{
    for (Voice &voice : voices)
        if (voice.used && voice.channel == channel && (also_held || !voice.held))
        {
            voice.held = false;
            voice.stage = Stage::Release;
        }
}

void Synth::Retune(unsigned channel)
{
    for (Voice &voice : voices)
        if (voice.used && voice.channel == channel && !IsPercussion(channel))
            voice.step = StepOf(channels[channel], voice.key);
}

void Synth::NoteOn(unsigned channel, unsigned key, unsigned velocity)
{
    if (!velocity)
        return NoteOff(channel, key);
    base_level = base_level && channel >= FirstOfBaseLevel;
    // By the family of eight instruments: piano, bells, organ, guitar, bass, strings,
    // ensemble, brass, reed, pipe, lead, pad, effects, ethnic, percussive, noises
    struct Family
    {
        Wave wave;
        bool holds; // while the key is down, as an organ does and a piano does not
    };
    static constexpr std::array<Family, 16> families = {{{Wave::Triangle, false}, {Wave::Triangle, false}, {Wave::Square, true}, {Wave::Triangle, false},
                                                         {Wave::Triangle, false}, {Wave::Square, true}, {Wave::Square, true}, {Wave::Square, true},
                                                         {Wave::Square, true}, {Wave::Triangle, true}, {Wave::Square, true}, {Wave::Triangle, true},
                                                         {Wave::Triangle, false}, {Wave::Triangle, false}, {Wave::Noise, false}, {Wave::Noise, false}}};
    // The same note again takes its own voice, else a free one, else the oldest.
    const auto rank = [&](const Voice &voice) {
        return !voice.used ? 1u : voice.channel == channel && voice.key == key ? 0u : voice.age + 2;
    };
    Voice &voice = *std::min_element(voices.begin(), voices.end(), [&](const Voice &a, const Voice &b) { return rank(a) < rank(b); });
    voice = {};
    voice.used = voice.held = true;
    voice.channel = channel;
    voice.key = key;
    voice.velocity = velocity;
    voice.age = ++clock;
    voice.noise = 0x1234abcd + key * 2654435761U;
    if (IsPercussion(channel))
    {
        const Percussion hit = PercussionOf(key);
        voice.wave = hit.wave;
        voice.step = hit.step;
        voice.attack = LevelStep(2);
        voice.decay = LevelStep(hit.milliseconds);
        voice.release = LevelStep(40);
        return;
    }
    const Family family = families[channels[channel].program / 8];
    voice.wave = family.wave;
    voice.step = StepOf(channels[channel], key);
    voice.attack = LevelStep(family.holds ? 15 : 4);
    voice.decay = LevelStep(family.holds ? 60 : 900);
    voice.sustain = family.holds ? FullLevel * 3 / 4 : 0;
    voice.release = LevelStep(family.holds ? 120 : 80);
}

void Synth::NoteOff(unsigned channel, unsigned key)
{
    for (Voice &voice : voices)
        if (voice.used && voice.held && voice.channel == channel && voice.key == key)
        {
            voice.held = false;
            if (!channels[channel].sustains)
                voice.stage = Stage::Release;
        }
}

void Synth::Control(unsigned channel, unsigned number, unsigned value)
{
    enum : unsigned
    {
        Volume = 7, Pan = 10, Expression = 11, Pedal = 64, SoundOff = 120, ResetAll = 121, NotesOff = 123
    };
    Channel &state = channels[channel];
    if (number == Volume)
        state.volume = value;
    else if (number == Pan)
        state.pan = value;
    else if (number == Expression)
        state.expression = value;
    else if (number == Pedal)
    {
        state.sustains = value >= 64;
        if (!state.sustains)
            Release(channel, false);
    }
    else if (number == SoundOff)
    {
        for (Voice &voice : voices)
            if (voice.channel == channel)
                voice = {};
    }
    else if (number == ResetAll)
    {
        state = {.program = state.program};
        Retune(channel);
    }
    else if (number >= NotesOff) // the higher ones also change how notes are played
        Release(channel, true);
}

void Synth::Short(uint32_t message)
{
    const unsigned status = message & 0xff, first = message >> 8 & 0x7f, second = message >> 16 & 0x7f;
    const unsigned channel = status & 15;
    if (status == 0xff)
        return Reset();
    switch (status >> 4)
    {
    case 8:
        return NoteOff(channel, first);
    case 9:
        return NoteOn(channel, first, second);
    case 11:
        return Control(channel, first, second);
    case 12:
        channels[channel].program = first;
        return;
    case 14:
        channels[channel].bend = first | second << 7;
        return Retune(channel);
    default: // pressure on keys changes nothing here
        return;
    }
}

void Synth::Long(const std::vector<uint8_t> &message)
{
    constexpr uint8_t Exclusive = 0xf0, AnyTime = 0x7e, AtOnce = 0x7f;
    if (message.size() < 6 || message[0] != Exclusive)
        return;
    if (message[1] == AnyTime && message[3] == 9) // General MIDI on
        Reset();
    else if (message[1] == AtOnce && message.size() >= 8 && message[3] == 4 && message[4] == 1)
        volume = (message[5] & 0x7f) | (message[6] & 0x7fU) << 7;
}

// The envelope for the next frame; false when the note has died away
bool Synth::NextLevel(Voice &voice)
{
    switch (voice.stage)
    {
    case Stage::Attack:
        voice.level = std::min(voice.level + voice.attack, FullLevel);
        if (voice.level == FullLevel)
            voice.stage = Stage::Decay;
        return true;
    case Stage::Decay:
        voice.level = std::max(voice.level, voice.sustain + voice.decay) - voice.decay;
        if (voice.level == voice.sustain)
            voice.stage = Stage::Sustain;
        return voice.level;
    case Stage::Sustain:
        return voice.level;
    case Stage::Release:
        voice.level = std::max(voice.level, voice.release) - voice.release;
        return voice.level;
    }
    return false;
}

int Synth::NextSample(Voice &voice)
{
    const uint32_t before = voice.phase;
    voice.phase += voice.step;
    if (voice.wave == Wave::Square)
        return voice.phase < 0x80000000 ? 32767 : -32768;
    if (voice.wave == Wave::Triangle)
    {
        const int half = int(voice.phase >> 15); // up to 0FFFFh, and down again from there
        return half < 0x10000 ? half - 0x8000 : 0x17fff - half;
    }
    if (voice.phase < before)
        voice.noise = voice.noise >> 1 ^ (voice.noise & 1 ? 0xd0000001 : 0);
    return int16_t(voice.noise);
}

void Synth::Add(int32_t *frames, size_t count)
{
    constexpr unsigned Most = 127, Middle = 64;
    for (Voice &voice : voices)
    {
        if (!voice.used)
            continue;
        const Channel &channel = channels[voice.channel];
        const double gain = double(VoiceGain) / 32768 * voice.velocity / Most * channel.volume / Most * channel.expression / Most * volume / MostVolume;
        const double left = gain * std::min(double(Most - channel.pan) / (Most - Middle), 1.0), right = gain * std::min(double(channel.pan) / Middle, 1.0);
        for (size_t i = 0; i < count && voice.used; ++i)
        {
            voice.used = NextLevel(voice);
            const double sample = double(NextSample(voice)) * voice.level / FullLevel;
            frames[i * 2] += int32_t(sample * left);
            frames[i * 2 + 1] += int32_t(sample * right);
        }
    }
}

} // namespace neo3x
