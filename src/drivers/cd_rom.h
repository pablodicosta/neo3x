// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright Andreas Horvath and the Neo98 contributors
// Adapted from Neo98's src/x86_mscdex.cpp; changed for neo3x on 2026-12-31: neo3x's
// names and layout, one drive, what MSCDEX 2.25 answers under MS-DOS (measured:
// docs/DRIVERS.md), and reading sectors.
//
// The CD-ROM drive as MSCDEX and its driver offer it: INT 2Fh with AH = 15h, and
// requests for the drive itself, which MCICDA.DRV makes to play the tracks of a CD.
#pragma once
#include <cstdint>
#include <memory>
#include <utility>
#include "cpu/native_cpu.h"
#include "dos/disk.h"
#include "sound/player.h"

namespace neo3x
{

class Kernel;

class CdRom
{
  public:
    CdRom(Kernel &owner, std::shared_ptr<Player> shared) : kernel(owner), player(std::move(shared)) {}

    // INT 2Fh from protected mode. MSCDEX does not know its pointers there, so
    // functions with one do nothing.
    void Interrupt(Registers &r) const { Serve(r, false); }
    // The same with the addresses of real mode, by function 0300h of INT 31h
    void FromRealMode(Registers &r) const { Serve(r, true); }

  private:
    void Serve(Registers &r, bool real_mode) const;
    // Memory below 1 MB, by a segment and an offset of real mode; or null
    uint8_t *At(uint32_t pointer, uint32_t size) const;
    // Of the first CD-ROM drive, or DriveCount
    unsigned Drive() const;
    // Nothing if the drive is empty
    std::shared_ptr<Disk> InDrive() const;
    // What goes into AX with the carry flag, or 0
    uint16_t ReadData(uint32_t first, uint32_t count, uint32_t pointer) const;
    // One for the drive; the result is the word for its status.
    uint16_t Request(uint8_t *header) const;
    uint16_t Ask(uint8_t *block, const std::shared_ptr<Disk> &disk) const;
    uint16_t Command(const uint8_t *block) const;
    uint16_t Play(const std::shared_ptr<Disk> &disk, uint32_t start, uint32_t count) const;

    Kernel &kernel;
    std::shared_ptr<Player> player;
};

} // namespace neo3x
