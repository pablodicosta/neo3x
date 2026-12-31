// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright Andreas Horvath and the Neo98 contributors
// Adapted from Neo98's src/cd_audio.h and .cpp; changed for neo3x on 2026-12-31:
// neo3x's names and layout, one drive, it stops when its CD is taken out, and it adds
// its sound to that of others.
//
// Plays the sound of a CD, as the drive itself does on a PC: a program only says
// from where to where.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include "dos/disk.h"

namespace neo3x
{

class CdPlayer
{
  public:
    // Copies one sector of the CD, or says that it is not there any more.
    using Reader = std::function<bool(uint32_t sector, uint8_t *at)>;
    struct State
    {
        bool playing = false, paused = false;
        uint32_t start = 0, end = 0, position = 0; // in sectors; the end is behind the last one
    };
    struct Volume
    {
        uint8_t left = 0xff, right = 0xff;
    };

    void Play(uint32_t start, uint32_t end, Reader reader);
    // A CD that plays waits where it is. One that waits forgets where.
    void Stop();
    // False if it does not wait
    bool Resume();
    State Now() const;
    void SetVolume(Volume now);
    Volume HowLoud() const;

    // The player's, in the host's thread: adds the next frames, left and right.
    void Add(int32_t *frames, size_t count);

  private:
    static constexpr unsigned FramesInSector = CdTrack::SectorBytes / 4;

    mutable std::mutex mutex;
    Reader read;
    State state;
    Volume volume;
    std::array<uint8_t, CdTrack::SectorBytes> sector = {};
    unsigned frame = 0; // in this sector
};

} // namespace neo3x
