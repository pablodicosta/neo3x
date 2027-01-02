// SPDX-License-Identifier: GPL-2.0-or-later
// The layout is FAT12's as Microsoft published it.
#include "dos/floppy_image.h"
#include <algorithm>
#include <bit>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <system_error>
#include <unistd.h>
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
constexpr unsigned LastCluster = 0xfff;
constexpr uint8_t Deleted = 0xe5, StandsForE5 = 5;
constexpr unsigned Settable = ReadOnly | Hidden | System | Archive;
// In an entry of a folder, behind the name
constexpr unsigned AttributesAt = 11, TimeAt = 22, DateAt = 24, ClusterAt = 26, SizePlace = 28;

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
    constexpr size_t ParametersAt = 11;
    shape = DiskShape::From(&bytes[ParametersAt]);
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
    if (!name.empty() && name[0] == StandsForE5)
        name[0] = char(Deleted);
    const std::string extension = part(entry + 8, 3);
    return UpperCase(extension.empty() ? name : name + "." + extension);
}

// And back, as 11 characters
std::string NameInEntry(const std::string &name)
{
    const size_t dot = name.find('.');
    std::string text = name.substr(0, dot);
    text.resize(8, ' ');
    text += dot == std::string::npos ? "" : name.substr(dot + 1);
    text.resize(NameSize, ' ');
    if (uint8_t(text[0]) == Deleted)
        text[0] = char(StandsForE5);
    return text;
}

bool FindShape(const std::vector<uint8_t> &bytes, DiskShape &shape)
{
    if (ShapeInFirstSector(bytes, shape))
        return true;
    const auto *const known = std::find_if(std::begin(KnownShapes), std::end(KnownShapes),
                                           [&](const KnownShape &one) { return size_t(one.sectors) * SectorSize == bytes.size(); });
    // The table of clusters begins with the kind of the disk.
    if (known == std::end(KnownShapes) || bytes[SectorSize] != known->medium)
        return false;
    shape = ShapeOf(*known);
    return true;
}

} // namespace

bool FloppyImage::HasSizeOfOne(const std::filesystem::path &file)
{
    std::error_code error;
    const uintmax_t size = std::filesystem::file_size(file, error);
    return !error && size >= KnownShapes[0].sectors * SectorSize && size <= LargestImage;
}

DiskShape FloppyImage::UsualShape() { return ShapeOf(Usual); }

namespace
{

int64_t WrittenAt(const struct stat &status) { return int64_t(status.st_mtim.tv_sec) * 1000000000 + status.st_mtim.tv_nsec; }

} // namespace

std::shared_ptr<FloppyImage> FloppyImage::Read(const std::filesystem::path &file, std::string &error)
{
    // Those in use, by the file: two of them for one file would write over each other.
    static std::mutex mutex;
    static std::map<std::pair<dev_t, ino_t>, std::weak_ptr<FloppyImage>> in_use;
    std::error_code none;
    struct stat status = {};
    std::ifstream stream(file, std::ios::binary);
    if (!stream || stat(file.c_str(), &status))
    {
        error = std::strerror(errno);
        return nullptr;
    }
    if (!HasSizeOfOne(file))
    {
        error = "it has " + std::to_string(std::filesystem::file_size(file, none)) + " bytes, and the images of floppies have 160 KB to 3 MB";
        return nullptr;
    }
    const std::lock_guard lock(mutex);
    std::weak_ptr<FloppyImage> &known = in_use[{status.st_dev, status.st_ino}];
    if (std::shared_ptr<FloppyImage> same = known.lock(); same && same->written_at == WrittenAt(status))
        return same;
    std::vector<uint8_t> contents(std::istreambuf_iterator<char>(stream), {});
    DiskShape shape;
    if (!FindShape(contents, shape))
    {
        error = "it does not begin like a floppy of DOS";
        return nullptr;
    }
    contents.resize(std::max(contents.size(), size_t(shape.sectors) * SectorSize));
    std::shared_ptr<FloppyImage> disk(new FloppyImage(file, std::move(contents), shape, open(file.c_str(), O_RDWR | O_CLOEXEC)));
    disk->written_at = WrittenAt(status);
    known = disk;
    return disk;
}

FloppyImage::~FloppyImage()
{
    if (descriptor >= 0)
        close(descriptor);
}

// --- The file of the host

void FloppyImage::Changed(size_t from, size_t size)
{
    for (size_t done = 0; done < size;)
    {
        const ssize_t written = pwrite(descriptor, &bytes[from + done], size - done, off_t(from + done));
        if (written <= 0)
        {
            failed = true;
            return;
        }
        done += size_t(written);
    }
    struct stat status = {};
    if (!fstat(descriptor, &status))
        written_at = WrittenAt(status);
}

DosError FloppyImage::Result() { return std::exchange(failed, false) ? AccessDenied : NoError; }

// A word or a double word
void FloppyImage::Store(size_t place, uint32_t value, unsigned size)
{
    if (size == 4)
        Store32(&bytes[place], value);
    else
        Store16(&bytes[place], uint16_t(value));
    Changed(place, size);
}

bool FloppyImage::ReadSectors(uint32_t first, uint32_t count, uint8_t *at) const
{
    const uint64_t begin = uint64_t(first) * SectorSize, size = uint64_t(count) * SectorSize;
    if (begin + size > bytes.size())
        return false;
    std::copy_n(bytes.begin() + ptrdiff_t(begin), size, at);
    return true;
}

bool FloppyImage::WriteSectors(uint32_t first, uint32_t count, const uint8_t *at)
{
    const uint64_t begin = uint64_t(first) * SectorSize, size = uint64_t(count) * SectorSize;
    if (IsProtected() || begin + size > bytes.size())
        return false;
    std::copy_n(at, size, bytes.begin() + ptrdiff_t(begin));
    Changed(begin, size);
    DiskShape now;
    if (!first && FindShape(bytes, now))
        shape = now;
    return !Result();
}

// --- Clusters

unsigned FloppyImage::NextCluster(unsigned cluster) const
{
    const size_t at = size_t(shape.reserved) * SectorSize + cluster * 3 / 2;
    if (at + 1 >= bytes.size())
        return 0;
    const unsigned pair = Load16(&bytes[at]);
    return cluster & 1 ? pair >> 4 : pair & 0xfff;
}

// In all copies of the table
void FloppyImage::SetNext(unsigned cluster, unsigned next)
{
    for (unsigned copy = 0; copy < shape.fats; ++copy)
    {
        const size_t at = size_t(shape.reserved + copy * shape.fat_sectors) * SectorSize + cluster * 3 / 2;
        const unsigned pair = Load16(&bytes[at]);
        Store(at, cluster & 1 ? (pair & 0x000f) | next << 4 : (pair & 0xf000) | next, 2);
    }
}

size_t FloppyImage::PlaceOfCluster(unsigned cluster) const
{
    return (shape.FirstDataSector() + size_t(cluster - 2) * shape.cluster_sectors) * SectorSize;
}

// As far as it is whole: an image may be damaged.
std::vector<unsigned> FloppyImage::Chain(unsigned first) const
{
    std::vector<unsigned> chain;
    for (unsigned cluster = first; IsCluster(cluster) && chain.size() < shape.Clusters();
         cluster = NextCluster(cluster))
        chain.push_back(cluster);
    return chain;
}

unsigned FloppyImage::TakeCluster()
{
    for (unsigned cluster = 2; IsCluster(cluster); ++cluster)
        if (!NextCluster(cluster))
        {
            SetNext(cluster, LastCluster);
            const size_t place = PlaceOfCluster(cluster);
            std::fill_n(bytes.begin() + ptrdiff_t(place), ClusterSize(), uint8_t(0));
            Changed(place, ClusterSize());
            return cluster;
        }
    return 0;
}

void FloppyImage::FreeClusters(unsigned first)
{
    for (const unsigned cluster : Chain(first))
        SetNext(cluster, 0);
}

uint64_t FloppyImage::FreeBytes() const
{
    uint64_t free = 0;
    for (unsigned cluster = 2; IsCluster(cluster); ++cluster)
        free += NextCluster(cluster) == 0;
    return free * ClusterSize();
}

// --- Folders

ImageDisk::Entry FloppyImage::Root() const
{
    Entry root;
    root.attributes = Directory;
    return root;
}

// The root lies at a fixed place, everything else in clusters.
std::vector<size_t> FloppyImage::Slots(const Entry &folder) const
{
    std::vector<size_t> slots;
    const auto add = [&](size_t place, size_t size) {
        for (size_t at = place; at + EntrySize <= std::min(place + size, bytes.size()); at += EntrySize)
            slots.push_back(at);
    };
    if (!folder.first)
        add(size_t(shape.RootSector()) * SectorSize, size_t(shape.root_entries) * EntrySize);
    for (const unsigned cluster : Chain(folder.first))
        add(PlaceOfCluster(cluster), ClusterSize());
    return slots;
}

std::vector<ImageDisk::Entry> FloppyImage::Entries(const Entry &folder) const
{
    std::vector<Entry> entries;
    for (const size_t place : Slots(folder))
    {
        const uint8_t *const at = &bytes[place];
        if (!at[0]) // nothing behind it
            break;
        if (at[0] == Deleted || at[0] == '.' || at[AttributesAt] & VolumeLabel) // also a part of a long name
            continue;
        Entry entry;
        entry.name = NameOf(at);
        entry.attributes = at[AttributesAt] & (Settable | Directory);
        entry.time = {Load16(at + TimeAt), Load16(at + DateAt)};
        entry.first = Load16(at + ClusterAt);
        entry.size = entry.attributes & Directory ? 0 : SizeAt(place);
        entry.place = place;
        entries.push_back(std::move(entry));
    }
    return entries;
}

size_t FloppyImage::LabelSlot() const
{
    for (const size_t place : Slots(Root()))
    {
        if (!bytes[place])
            break;
        if (bytes[place] != Deleted && (bytes[place + AttributesAt] & (VolumeLabel | Directory | System)) == VolumeLabel)
            return place;
    }
    return 0;
}

std::string FloppyImage::Label() const
{
    const size_t place = LabelSlot();
    std::string label(reinterpret_cast<const char *>(&bytes[place]), place ? NameSize : 0);
    label.erase(label.find_last_not_of(' ') + 1);
    return label;
}

unsigned FloppyImage::LabelAttributes() const
{
    const size_t place = LabelSlot();
    return place ? bytes[place + AttributesAt] & (Settable | VolumeLabel) : unsigned(VolumeLabel);
}

DosError FloppyImage::Relabel(const std::string &name)
{
    if (IsProtected())
        return WriteProtected;
    const size_t place = LabelSlot();
    if (!place)
        return FileNotFound;
    if (name.empty())
        Erase(place);
    else
    {
        std::copy_n(name.begin(), std::min<size_t>(name.size(), NameSize), bytes.begin() + ptrdiff_t(place));
        Changed(place, NameSize);
    }
    return Result();
}

// The folder where it is or would be, and its name there
DosError FloppyImage::ParentOf(const std::string &path, Entry &parent, std::string &name) const
{
    const size_t end = path.rfind('\\');
    name = path.substr(end == std::string::npos ? 0 : end + 1);
    if (Walk(end == std::string::npos ? "" : path.substr(0, end), parent) || !(parent.attributes & Directory))
        return PathNotFound;
    std::string possible;
    return ShortName(name, possible) && possible == name && name.find_first_of("*?") == std::string::npos ? NoError : FileNotFound;
}

// The root has a fixed number of them, any other folder grows.
size_t FloppyImage::FreeSlot(const Entry &folder)
{
    const std::vector<size_t> slots = Slots(folder);
    for (size_t i = 0; i < slots.size(); ++i)
    {
        if (bytes[slots[i]] && bytes[slots[i]] != Deleted)
            continue;
        if (!bytes[slots[i]] && i + 1 < slots.size() && bytes[slots[i + 1]]) // the end moves on
        {
            bytes[slots[i + 1]] = 0;
            Changed(slots[i + 1], 1);
        }
        return slots[i];
    }
    const unsigned more = folder.first ? TakeCluster() : 0;
    if (!more)
        return 0;
    SetNext(Chain(folder.first).back(), more);
    return PlaceOfCluster(more);
}

void FloppyImage::Fill(size_t slot, const std::string &name, unsigned attributes, unsigned first, DosTime time)
{
    const std::string stored = NameInEntry(name);
    std::fill_n(bytes.begin() + ptrdiff_t(slot), EntrySize, uint8_t(0));
    std::copy(stored.begin(), stored.end(), bytes.begin() + ptrdiff_t(slot));
    bytes[slot + AttributesAt] = uint8_t(attributes);
    Store16(&bytes[slot + TimeAt], time.time);
    Store16(&bytes[slot + DateAt], time.date);
    Store16(&bytes[slot + ClusterAt], uint16_t(first));
    Changed(slot, EntrySize);
}

DosError FloppyImage::NewEntry(const std::string &path, unsigned attributes, unsigned first, size_t &slot)
{
    Entry parent;
    std::string name;
    if (const DosError error = ParentOf(path, parent, name))
        return error;
    slot = FreeSlot(parent);
    if (!slot)
        return AccessDenied; // it is full
    Fill(slot, name, attributes, first, DosTime::From(std::time(nullptr)));
    return NoError;
}

void FloppyImage::Erase(size_t slot)
{
    bytes[slot] = Deleted;
    Changed(slot, 1);
    ++erased[slot];
}

void FloppyImage::Touch(size_t slot)
{
    const DosTime now = DosTime::From(std::time(nullptr));
    Store(slot + TimeAt, now.time, 2);
    Store(slot + DateAt, now.date, 2);
    bytes[slot + AttributesAt] |= Archive;
    Changed(slot + AttributesAt, 1);
}

// --- Files

uint32_t FloppyImage::SizeAt(size_t slot) const { return std::min(Load32(&bytes[slot + SizePlace]), uint32_t(LargestImage)); }

// What is missing in a damaged image is an error.
ssize_t FloppyImage::ReadAt(size_t slot, uint32_t from, uint8_t *at, size_t size) const
{
    const uint32_t all = SizeAt(slot);
    size = from < all ? std::min<size_t>(size, all - from) : 0;
    const std::vector<unsigned> chain = size ? Chain(Load16(&bytes[slot + ClusterAt])) : std::vector<unsigned>();
    for (size_t done = 0; done < size;)
    {
        const size_t place = from + done, in_cluster = place % ClusterSize(), count = std::min(size - done, ClusterSize() - in_cluster);
        if (place / ClusterSize() >= chain.size())
            return -1;
        std::copy_n(bytes.begin() + ptrdiff_t(PlaceOfCluster(chain[place / ClusterSize()]) + in_cluster), count, at + done);
        done += count;
    }
    return ssize_t(size);
}

bool FloppyImage::Reserve(size_t slot, uint64_t size)
{
    std::vector<unsigned> chain = Chain(Load16(&bytes[slot + ClusterAt]));
    const uint64_t has = chain.size() * ClusterSize();
    if (size > has && size - has > FreeBytes())
        return false;
    while (chain.size() * ClusterSize() < size)
    {
        const unsigned more = TakeCluster();
        if (!more)
            return false;
        if (chain.empty())
            Store(slot + ClusterAt, more, 2);
        else
            SetNext(chain.back(), more);
        chain.push_back(more);
    }
    if (const uint32_t old = SizeAt(slot), rest = old % ClusterSize(); rest && old < size && old < chain.size() * ClusterSize()) // behind the old end
    {
        const size_t place = PlaceOfCluster(chain[old / ClusterSize()]) + rest;
        std::fill_n(bytes.begin() + ptrdiff_t(place), ClusterSize() - rest, uint8_t(0));
        Changed(place, ClusterSize() - rest);
    }
    return true;
}

// All of it, or nothing if the disk has no room for that
ssize_t FloppyImage::WriteAt(size_t slot, uint32_t from, const uint8_t *at, size_t size)
{
    if (!Reserve(slot, uint64_t(from) + size))
        size = 0;
    const std::vector<unsigned> chain = Chain(Load16(&bytes[slot + ClusterAt]));
    for (size_t done = 0; done < size;)
    {
        const size_t place = from + done, in_cluster = place % ClusterSize(), count = std::min(size - done, ClusterSize() - in_cluster);
        const size_t to = PlaceOfCluster(chain[place / ClusterSize()]) + in_cluster;
        std::copy_n(at + done, count, bytes.begin() + ptrdiff_t(to));
        Changed(to, count);
        done += count;
    }
    if (size && from + size > SizeAt(slot))
        Store(slot + SizePlace, uint32_t(from + size), 4);
    Touch(slot);
    return Result() ? -1 : ssize_t(size);
}

void FloppyImage::SetSize(size_t slot, uint32_t size)
{
    if (!Reserve(slot, size))
        return;
    const std::vector<unsigned> chain = Chain(Load16(&bytes[slot + ClusterAt]));
    const size_t needed = (size + ClusterSize() - 1) / ClusterSize();
    if (needed < chain.size())
    {
        FreeClusters(chain[needed]);
        if (needed)
            SetNext(chain[needed - 1], LastCluster);
        else
            Store(slot + ClusterAt, 0, 2);
    }
    Store(slot + SizePlace, size, 4);
    Touch(slot);
}

class FloppyImage::File final : public DiskFile
{
  public:
    File(std::shared_ptr<FloppyImage> disk, size_t where) : image(std::move(disk)), slot(where), life(image->erased[where]) {}

    ssize_t Read(uint8_t *at, size_t size) override
    {
        const ssize_t done = IsThere() ? image->ReadAt(slot, uint32_t(place), at, size) : -1;
        place += std::max<ssize_t>(done, 0);
        return done;
    }
    ssize_t Write(const uint8_t *at, size_t size) override
    {
        const ssize_t done = IsThere() && !IsProtected() ? image->WriteAt(slot, uint32_t(place), at, size) : -1;
        place += std::max<ssize_t>(done, 0);
        return done;
    }
    int64_t Seek(int64_t distance, int origin) override
    {
        const int64_t wanted = distance + (origin == SEEK_SET ? 0 : origin == SEEK_CUR ? place : IsThere() ? int64_t(image->SizeAt(slot)) : 0);
        return wanted < 0 || wanted > int64_t(UINT32_MAX) ? -1 : place = wanted;
    }
    bool EndHere() override
    {
        if (!IsThere() || IsProtected())
            return false;
        image->SetSize(slot, uint32_t(place));
        return !image->Result();
    }
    DosTime Time() const override { return {Load16(&image->bytes[slot + TimeAt]), Load16(&image->bytes[slot + DateAt])}; }
    bool SetTime(std::time_t seconds) override
    {
        if (!IsThere() || IsProtected())
            return false;
        const DosTime time = DosTime::From(seconds);
        image->Store(slot + TimeAt, time.time, 2);
        image->Store(slot + DateAt, time.date, 2);
        return !image->Result();
    }
    bool IsProtected() const override { return image->IsProtected(); }

  private:
    bool IsThere() const { return image->erased[slot] == life; }

    const std::shared_ptr<FloppyImage> image;
    const size_t slot; // its entry
    const unsigned life;
    int64_t place = 0;
};

DosError FloppyImage::Open(const std::string &path, Access access, std::shared_ptr<DiskFile> &file)
{
    Entry entry;
    if (const DosError error = Walk(path, entry))
        return error;
    if (entry.attributes & Directory || (access != Access::Read && entry.attributes & ReadOnly))
        return AccessDenied;
    file = std::make_shared<File>(shared_from_this(), entry.place);
    return NoError;
}

DosError FloppyImage::Create(const std::string &path, unsigned attributes, bool only_new, std::shared_ptr<DiskFile> &file)
{
    if (IsProtected())
        return WriteProtected;
    Entry entry;
    const DosError error = Walk(path, entry);
    if (error && error != FileNotFound)
        return error;
    if (!error && only_new)
        return FileExists;
    if (!error && entry.attributes & (Directory | ReadOnly))
        return AccessDenied;
    if (attributes & VolumeLabel && LabelSlot())
        return AccessDenied;
    attributes = (attributes & (ReadOnly | Hidden | System | VolumeLabel)) | Archive;
    if (error)
    {
        if (const DosError failure = NewEntry(path, attributes, 0, entry.place))
            return failure;
    }
    else
    {
        SetSize(entry.place, 0);
        bytes[entry.place + AttributesAt] = uint8_t(attributes);
        Changed(entry.place + AttributesAt, 1);
    }
    file = std::make_shared<File>(shared_from_this(), entry.place);
    return Result();
}

DosError FloppyImage::WriteLater(const std::string &path, const std::string &text)
{
    std::shared_ptr<DiskFile> file;
    if (const DosError error = Create(path, 0, false, file))
        return error;
    return file->Write(reinterpret_cast<const uint8_t *>(text.data()), text.size()) == ssize_t(text.size()) ? NoError : AccessDenied;
}

DosError FloppyImage::SetAttributes(const std::string &path, unsigned attributes)
{
    if (IsProtected())
        return WriteProtected;
    Entry entry;
    if (const DosError error = Walk(path, entry))
        return error;
    if (!entry.place || attributes & (VolumeLabel | Directory))
        return AccessDenied;
    bytes[entry.place + AttributesAt] = uint8_t((attributes & Settable) | (entry.attributes & Directory));
    Changed(entry.place + AttributesAt, 1);
    return Result();
}

DosError FloppyImage::Remove(const std::string &path)
{
    if (IsProtected())
        return WriteProtected;
    Entry entry;
    if (const DosError error = Walk(path, entry))
        return error;
    if (entry.attributes & Directory)
        return FileNotFound;
    if (entry.attributes & ReadOnly)
        return AccessDenied;
    FreeClusters(entry.first);
    Erase(entry.place);
    return Result();
}

// Into another folder too, but folders only get another name.
DosError FloppyImage::Rename(const std::string &from, const std::string &to)
{
    if (IsProtected())
        return WriteProtected;
    Entry entry, target, old_parent, new_parent;
    std::string old_name, new_name;
    if (const DosError error = Walk(from, entry))
        return error;
    if (!entry.place || !Walk(to, target))
        return AccessDenied;
    if (const DosError error = ParentOf(to, new_parent, new_name))
        return error;
    if (const DosError error = ParentOf(from, old_parent, old_name))
        return error;
    size_t slot = entry.place;
    if (old_parent.first != new_parent.first)
    {
        if (entry.attributes & Directory || !(slot = FreeSlot(new_parent)))
            return AccessDenied;
        std::copy_n(bytes.begin() + ptrdiff_t(entry.place), EntrySize, bytes.begin() + ptrdiff_t(slot));
        Changed(slot, EntrySize);
        Erase(entry.place);
    }
    const std::string stored = NameInEntry(new_name);
    std::copy(stored.begin(), stored.end(), bytes.begin() + ptrdiff_t(slot));
    Changed(slot, NameSize);
    return Result();
}

DosError FloppyImage::MakeDirectory(const std::string &path)
{
    if (IsProtected())
        return WriteProtected;
    Entry entry, parent;
    std::string name;
    if (const DosError error = Walk(path, entry); error != FileNotFound)
        return error ? error : AccessDenied;
    if (const DosError error = ParentOf(path, parent, name))
        return error;
    const unsigned cluster = TakeCluster();
    if (!cluster)
        return AccessDenied;
    size_t slot = 0;
    if (const DosError error = NewEntry(path, Directory, cluster, slot))
    {
        FreeClusters(cluster);
        return error;
    }
    // Itself and the folder above it, which is 0 for the root
    const DosTime time{Load16(&bytes[slot + TimeAt]), Load16(&bytes[slot + DateAt])};
    Fill(PlaceOfCluster(cluster), ".", Directory, cluster, time);
    Fill(PlaceOfCluster(cluster) + EntrySize, "..", Directory, parent.first, time);
    for (const size_t at : {PlaceOfCluster(cluster), PlaceOfCluster(cluster) + EntrySize}) // dots are no part of a usual name
    {
        const size_t dots = at == PlaceOfCluster(cluster) ? 1 : 2;
        std::fill_n(bytes.begin() + ptrdiff_t(at), NameSize, uint8_t(' '));
        std::fill_n(bytes.begin() + ptrdiff_t(at), dots, uint8_t('.'));
        Changed(at, NameSize);
    }
    return Result();
}

DosError FloppyImage::RemoveDirectory(const std::string &path)
{
    if (IsProtected())
        return WriteProtected;
    Entry entry;
    if (Walk(path, entry))
        return PathNotFound;
    if (!(entry.attributes & Directory) || !entry.place || !Entries(entry).empty())
        return AccessDenied;
    FreeClusters(entry.first);
    Erase(entry.place);
    return Result();
}

} // namespace neo3x
