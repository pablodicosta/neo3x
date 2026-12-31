// SPDX-License-Identifier: GPL-2.0-or-later
// The program that has opened one of the devices for sound, and how it wants to be
// told: with a message to a window or a task, or by a call.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>
#include "sound/format.h"

namespace neo3x
{

class Drivers;
class Guest;

// Errors of MMSYSTEM's
constexpr uint32_t SoundAllocated = 4, SoundInvalidHandle = 5, SoundNotSupported = 8, SoundInvalidParameter = 11, SoundBadFormat = 32,
                   SoundStillPlaying = 33, SoundNotPrepared = 34;
constexpr uint32_t OnlyAskForFormat = 1; // a flag of opening

struct SoundClient
{
    bool open = false;
    uint16_t device = 0;         // MMSYSTEM's number for it
    uint32_t told = 0, user = 0; // whom to tell, and the program's own double word
    uint16_t how = 0;            // what `told` is; 0: nobody

    // Reads a WAVEOPENDESC, and takes the program as the client if its format can be
    // had and it does not only ask. An error of MMSYSTEM's, or 0
    uint32_t OpenWave(const Guest &guest, uint32_t place, uint32_t flags, SoundFormat &format);
    // Through MMSYSTEM's DriverCallback; `block`: the place of its header, or 0
    void Tell(const Drivers &drivers, uint16_t message, uint32_t block, bool interrupting) const;
};

// A WAVEHDR
namespace wave_header
{
constexpr unsigned Data = 0, Length = 4, Recorded = 8, Flags = 16, Loops = 20, Size = 32;
constexpr uint32_t IsDone = 1, IsPrepared = 2, BeginsLoop = 4, EndsLoop = 8, IsQueued = 16;
// Marks it as the driver's, or as given back. An error of MMSYSTEM's, or 0
uint32_t Queue(const Guest &guest, uint32_t place);
void End(const Guest &guest, uint32_t place);
} // namespace wave_header

// The bytes of a block, which may be longer than a segment
std::vector<uint8_t> SoundBytes(const Guest &guest, uint32_t place, uint32_t length);
// And some for it, from this byte of it on
void PutSoundBytes(const Guest &guest, uint32_t place, uint32_t from, const uint8_t *bytes, uint32_t count);
// Fills an MMTIME. An error of MMSYSTEM's, or 0
uint32_t TellSoundPosition(const Guest &guest, uint32_t place, uint64_t bytes, const SoundFormat &format);
// What all devices tell of themselves first: maker, product, version and name;
// the rest is 0. And as much of it as the program wants.
std::vector<uint8_t> SoundCapabilities(std::string_view name, size_t size);
// Those of a device for wave output or recording
std::vector<uint8_t> WaveCapabilities(size_t size);
uint32_t GiveCapabilities(const Guest &guest, uint32_t place, const std::vector<uint8_t> &all, uint32_t size);

} // namespace neo3x
