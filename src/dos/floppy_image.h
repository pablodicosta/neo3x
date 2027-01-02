// SPDX-License-Identifier: GPL-2.0-or-later
// The image of a floppy: all its sectors, one after the other, with FAT12. It is read into
// memory. What programs write goes into the file of the host at once. If that file is
// read-only, the disk is write-protected.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <sys/types.h>
#include <utility>
#include <vector>
#include "dos/disk.h"

namespace neo3x
{

class FloppyImage final : public ImageDisk, public std::enable_shared_from_this<FloppyImage>
{
  public:
    // Nothing, with the reason, if it is no image of a floppy that DOS can read. A file that is
    // in use already is the same disk, unless somebody else wrote to it since.
    static std::shared_ptr<FloppyImage> Read(const std::filesystem::path &file, std::string &error);
    // Whether a file could be one, by its size
    static bool HasSizeOfOne(const std::filesystem::path &file);
    // The disks of a drive for 1.44 MB; also what a folder in it seems to be
    static DiskShape UsualShape();
    ~FloppyImage() override;

    std::string Label() const override;
    unsigned LabelAttributes() const override;
    DiskShape Shape() const override { return shape; }
    uint64_t FreeBytes() const override;
    bool ReadSectors(uint32_t first, uint32_t count, uint8_t *at) const override;
    bool WriteSectors(uint32_t first, uint32_t count, const uint8_t *at) override;
    bool IsProtected() const override { return descriptor < 0; }

    DosError Open(const std::string &path, Access access, std::shared_ptr<DiskFile> &file) override;
    DosError Create(const std::string &path, unsigned attributes, bool only_new, std::shared_ptr<DiskFile> &file) override;
    DosError WriteLater(const std::string &path, const std::string &text) override;
    DosError SetAttributes(const std::string &path, unsigned attributes) override;
    DosError Remove(const std::string &path) override;
    DosError Rename(const std::string &from, const std::string &to) override;
    DosError MakeDirectory(const std::string &path) override;
    DosError RemoveDirectory(const std::string &path) override;
    DosError Relabel(const std::string &name) override;

  protected:
    Entry Root() const override;
    std::vector<Entry> Entries(const Entry &folder) const override;

  private:
    // One that is open. It goes by its entry in the folder, which all who have it open share.
    class File;

    FloppyImage(const std::filesystem::path &file, std::vector<uint8_t> contents, const DiskShape &how, int opened)
        : ImageDisk(file), bytes(std::move(contents)), shape(how), descriptor(opened)
    {
    }
    ImageFile::Copy CopyOf(const Entry &) const override { return {}; } // Open does without

    // --- clusters
    unsigned ClusterSize() const { return shape.cluster_sectors * shape.sector_size; }
    bool IsCluster(unsigned number) const { return number >= 2 && number < shape.Clusters() + 2; }
    unsigned NextCluster(unsigned cluster) const;
    void SetNext(unsigned cluster, unsigned next);
    size_t PlaceOfCluster(unsigned cluster) const;
    std::vector<unsigned> Chain(unsigned first) const;
    // A free one, empty, as the last of its chain; 0 if the disk is full
    unsigned TakeCluster();
    void FreeClusters(unsigned first);

    // --- the entries of a folder
    std::vector<size_t> Slots(const Entry &folder) const; // all places for one
    DosError ParentOf(const std::string &path, Entry &parent, std::string &name) const;
    size_t FreeSlot(const Entry &folder); // 0 if there is none
    void Fill(size_t slot, const std::string &name, unsigned attributes, unsigned first, DosTime time);
    DosError NewEntry(const std::string &path, unsigned attributes, unsigned first, size_t &slot);
    void Erase(size_t slot);
    size_t LabelSlot() const; // 0 if the disk has none
    void Store(size_t place, uint32_t value, unsigned size);
    void Touch(size_t slot); // it is changed now

    // --- what is in a file
    uint32_t SizeAt(size_t slot) const;
    ssize_t ReadAt(size_t slot, uint32_t from, uint8_t *at, size_t size) const;
    ssize_t WriteAt(size_t slot, uint32_t from, const uint8_t *at, size_t size);
    // Makes room up to this size, with zeros behind the end. False, and nothing is changed, if the disk has not so much.
    bool Reserve(size_t slot, uint64_t size);
    void SetSize(size_t slot, uint32_t size);

    void Changed(size_t from, size_t size); // in the file of the host too
    DosError Result();                      // whether that worked since the last time

    std::vector<uint8_t> bytes; // of the whole disk: what a damaged image does not have is zero
    DiskShape shape;
    const int descriptor; // of the file; -1 if it is read-only
    bool failed = false;
    std::atomic<int64_t> written_at = 0; // when the file was written last, as far as is known here
    std::map<size_t, unsigned> erased; // how often an entry was: what is open there may be another file than now
};

} // namespace neo3x
