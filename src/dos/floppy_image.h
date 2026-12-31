// SPDX-License-Identifier: GPL-2.0-or-later
// The image of a floppy: all its sectors, one after the other, with FAT12. It is
// read into memory, and what a program sees is a disk that is write-protected.
#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "dos/disk.h"

namespace neo3x
{

class FloppyImage final : public ImageDisk
{
  public:
    // Nothing, with the reason, if it is no image of a floppy that DOS can read
    static std::shared_ptr<FloppyImage> Read(const std::filesystem::path &file, std::string &error);
    // Whether a file could be one, by its size
    static bool HasSizeOfOne(const std::filesystem::path &file);
    // The disks of a drive for 1.44 MB; also what a folder in it seems to be
    static DiskShape UsualShape();

    std::string Label() const override;
    DiskShape Shape() const override { return shape; }
    uint64_t FreeBytes() const override;
    bool ReadSectors(uint32_t first, uint32_t count, uint8_t *at) const override;

  protected:
    Entry Root() const override;
    std::vector<Entry> Entries(const Entry &folder) const override;
    ImageFile::Copy CopyOf(const Entry &file) const override;

  private:
    FloppyImage(std::filesystem::path file, std::vector<uint8_t> contents, const DiskShape &how)
        : ImageDisk(std::move(file)), bytes(std::make_shared<const std::vector<uint8_t>>(std::move(contents))), shape(how)
    {
    }
    unsigned NextCluster(unsigned cluster) const;
    size_t PlaceOfCluster(unsigned cluster) const;
    // All bytes of a file or folder; less if the image is damaged
    std::vector<uint8_t> Collect(const Entry &entry) const;

    const std::shared_ptr<const std::vector<uint8_t>> bytes;
    const DiskShape shape;
};

} // namespace neo3x
