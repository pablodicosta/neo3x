// SPDX-License-Identifier: GPL-2.0-or-later
// The layout is FAT12's as Microsoft published it.
#include "dos/floppy_image.h"
#include <algorithm>
#include <bit>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>
#include "cpu/bytes.h"
#include "dos/disk.h"

namespace neo3x
{

namespace
{

constexpr unsigned SectorSize = 512, EntrySize = 32, NameSize = 11, MostFatClusters = 4084; // more would be FAT16
constexpr uintmax_t LargestImage = 3U << 20;

// By the number of its sectors, for disks that do not say it, as those of DOS 1
struct KnownShape
{
    unsigned sectors, cluster_sectors, fats, root_entries, fat_sectors, track_sectors, heads;
    uint8_t medium;
};
constexpr KnownShape KnownShapes[] = {{320, 1, 2, 64, 1, 8, 1, 0xfe},   {360, 1, 2, 64, 2, 9, 1, 0xfc},   {640, 2, 2, 112, 1, 8, 2, 0xff},
                                      {720, 2, 2, 112, 2, 9, 2, 0xfd},  {1440, 2, 2, 112, 3, 9, 2, 0xf9}, {2400, 1, 2, 224, 7, 15, 2, 0xf9},
                                      {2880, 1, 2, 224, 9, 18, 2, 0xf0}, {5760, 2, 2, 240, 9, 36, 2, 0xf0}};
constexpr const KnownShape &Usual = KnownShapes[6];

DiskShape ShapeOf(const KnownShape &known)
{
    DiskShape shape;
    shape.sectors = known.sectors;
    shape.cluster_sectors = known.cluster_sectors;
    shape.fats = known.fats;
    shape.root_entries = known.root_entries;
    shape.fat_sectors = known.fat_sectors;
    shape.track_sectors = known.track_sectors;
    shape.heads = known.heads;
    shape.medium = known.medium;
    return shape;
}

// As the first sector says, with what does not fit together refused
bool ShapeInFirstSector(const std::vector<uint8_t> &bytes, DiskShape &shape)
{
    const uint8_t *const at = bytes.data();
    shape.sector_size = Load16(at + 11);
    shape.cluster_sectors = at[13];
    shape.reserved = Load16(at + 14);
    shape.fats = at[16];
    shape.root_entries = Load16(at + 17);
    shape.sectors = Load16(at + 19);
    shape.medium = at[21];
    shape.fat_sectors = Load16(at + 22);
    shape.track_sectors = Load16(at + 24);
    shape.heads = Load16(at + 26);
    return shape.sector_size == SectorSize && std::has_single_bit(shape.cluster_sectors) && shape.reserved && shape.fats && shape.fats <= 2 &&
           shape.root_entries && shape.medium >= 0xf0 && shape.fat_sectors && shape.FirstDataSector() < shape.sectors &&
           shape.Clusters() <= MostFatClusters && shape.fat_sectors * SectorSize * 2 / 3 >= shape.Clusters() &&
           size_t(shape.FirstDataSector()) * SectorSize < bytes.size();
}

// "HELLO   TXT" -> "HELLO.TXT"
std::string NameOf(const uint8_t *entry)
{
    const auto part = [](const uint8_t *from, size_t length) {
        std::string text(reinterpret_cast<const char *>(from), length);
        text.erase(text.find_last_not_of(' ') + 1);
        return text;
    };
    std::string name = part(entry, 8);
    if (!name.empty() && name[0] == 5) // stands for E5h, which marks what was deleted
        name[0] = char(0xe5);
    const std::string extension = part(entry + 8, 3);
    return UpperCase(extension.empty() ? name : name + "." + extension);
}

} // namespace

bool FloppyImage::HasSizeOfOne(const std::filesystem::path &file)
{
    std::error_code error;
    const uintmax_t size = std::filesystem::file_size(file, error);
    return !error && size >= KnownShapes[0].sectors * SectorSize && size <= LargestImage;
}

DiskShape FloppyImage::UsualShape() { return ShapeOf(Usual); }

std::shared_ptr<FloppyImage> FloppyImage::Read(const std::filesystem::path &file, std::string &error)
{
    std::error_code none;
    if (std::ifstream stream(file, std::ios::binary); !stream)
    {
        error = std::strerror(errno);
        return nullptr;
    }
    else if (!HasSizeOfOne(file))
    {
        error = "it has " + std::to_string(std::filesystem::file_size(file, none)) + " bytes, and the images of floppies have 160 KB to 3 MB";
        return nullptr;
    }
    else
    {
        std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(stream), {});
        DiskShape shape;
        if (!ShapeInFirstSector(bytes, shape))
        {
            const auto *const known = std::find_if(std::begin(KnownShapes), std::end(KnownShapes),
                                                   [&](const KnownShape &one) { return size_t(one.sectors) * SectorSize == bytes.size(); });
            // The table of clusters begins with the kind of the disk.
            if (known == std::end(KnownShapes) || bytes[SectorSize] != known->medium)
            {
                error = "it does not begin like a floppy of DOS";
                return nullptr;
            }
            shape = ShapeOf(*known);
        }
        return std::shared_ptr<FloppyImage>(new FloppyImage(file, std::move(bytes), shape));
    }
}

unsigned FloppyImage::NextCluster(unsigned cluster) const
{
    const size_t at = size_t(shape.reserved) * SectorSize + cluster * 3 / 2;
    if (at + 1 >= bytes->size())
        return 0;
    const unsigned pair = Load16(&(*bytes)[at]);
    return cluster & 1 ? pair >> 4 : pair & 0xfff;
}

size_t FloppyImage::PlaceOfCluster(unsigned cluster) const
{
    return (shape.FirstDataSector() + size_t(cluster - 2) * shape.cluster_sectors) * SectorSize;
}

uint64_t FloppyImage::FreeBytes() const
{
    uint64_t free = 0;
    for (unsigned cluster = 2; cluster < shape.Clusters() + 2; ++cluster)
        free += NextCluster(cluster) == 0;
    return free * shape.cluster_sectors * SectorSize;
}

bool FloppyImage::ReadSectors(uint32_t first, uint32_t count, uint8_t *at) const
{
    const uint64_t begin = uint64_t(first) * SectorSize, size = uint64_t(count) * SectorSize;
    if (begin + size > bytes->size())
        return false;
    std::copy_n(bytes->begin() + ptrdiff_t(begin), size, at);
    return true;
}

ImageDisk::Entry FloppyImage::Root() const
{
    Entry root;
    root.attributes = Directory;
    return root;
}

// The root lies at a fixed place, everything else in clusters.
std::vector<uint8_t> FloppyImage::Collect(const Entry &entry) const
{
    std::vector<uint8_t> all;
    const auto add = [&](size_t place, size_t size) {
        if (place >= bytes->size())
            return;
        const auto begin = bytes->begin() + ptrdiff_t(place);
        all.insert(all.end(), begin, begin + ptrdiff_t(std::min(size, bytes->size() - place)));
    };
    if (!entry.first && entry.attributes & Directory)
        add(size_t(shape.RootSector()) * SectorSize, size_t(shape.root_entries) * EntrySize);
    unsigned left = shape.Clusters(); // so that a circle ends
    for (unsigned cluster = entry.first; cluster >= 2 && cluster < shape.Clusters() + 2 && left; cluster = NextCluster(cluster), --left)
        add(PlaceOfCluster(cluster), size_t(shape.cluster_sectors) * SectorSize);
    if (!(entry.attributes & Directory))
        all.resize(entry.size);
    return all;
}

std::vector<ImageDisk::Entry> FloppyImage::Entries(const Entry &folder) const
{
    constexpr uint8_t Deleted = 0xe5;
    std::vector<Entry> entries;
    const std::vector<uint8_t> all = Collect(folder);
    for (size_t place = 0; place + EntrySize <= all.size() && all[place]; place += EntrySize)
    {
        const uint8_t *const at = &all[place];
        if (at[0] == Deleted || at[0] == '.' || at[NameSize] & VolumeLabel) // also a part of a long name
            continue;
        Entry entry;
        entry.name = NameOf(at);
        entry.attributes = at[NameSize] & (ReadOnly | Hidden | System | Directory | Archive);
        entry.time = {Load16(at + 22), Load16(at + 24)};
        entry.first = Load16(at + 26);
        entry.size = entry.attributes & Directory ? 0 : std::min(Load32(at + 28), uint32_t(LargestImage));
        entries.push_back(std::move(entry));
    }
    return entries;
}

ImageFile::Copy FloppyImage::CopyOf(const Entry &file) const
{
    return [contents = Collect(file)](uint32_t offset, uint8_t *at, size_t size) {
        std::copy_n(contents.begin() + ptrdiff_t(offset), size, at);
        return true;
    };
}

std::string FloppyImage::Label() const
{
    const std::vector<uint8_t> all = Collect(Root());
    for (size_t place = 0; place + EntrySize <= all.size() && all[place]; place += EntrySize)
        if (all[place] != 0xe5 && (all[place + NameSize] & (VolumeLabel | Directory | System)) == VolumeLabel)
        {
            std::string label(reinterpret_cast<const char *>(&all[place]), NameSize);
            label.erase(label.find_last_not_of(' ') + 1);
            return label;
        }
    return "";
}

} // namespace neo3x
