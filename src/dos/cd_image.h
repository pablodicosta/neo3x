// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright Andreas Horvath and the Neo98 contributors
// The image of a CD: a CUE sheet with the files that it names, which may have
// tracks of sound, or a single file with the data. A program sees the files of the
// first data track, by ISO 9660, with names cut to 8.3 as MSCDEX does.
//
// Adapted from Neo98's tools/host_cd_image.h; changed for neo3x on 2026-12-31:
// neo3x's names and layout, without Nero's images, Joliet and UDF, which DOS
// does not know; single files are recognized by what is in them; CUE sheets may name
// .WAV files, and in another case than the host.
#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "dos/disk.h"

namespace neo3x
{

class CdImage final : public ImageDisk
{
  public:
    // Nothing, with the reason, if it cannot be read
    static std::shared_ptr<CdImage> Read(const std::filesystem::path &file, std::string &error);

    std::string Label() const override { return label; }
    DiskShape Shape() const override;
    bool ReadSectors(uint32_t first, uint32_t count, uint8_t *at) const override;
    bool HasFiles() const override { return data != nullptr; }
    std::vector<CdTrack> Tracks() const override;
    // For any thread
    bool ReadSound(uint32_t sector, uint8_t *at) const override;

  protected:
    Entry Root() const override { return root; }
    std::vector<Entry> Entries(const Entry &folder) const override;
    ImageFile::Copy CopyOf(const Entry &file) const override;

  private:
    // Files of the host, which stay open
    struct Source
    {
        explicit Source(const std::filesystem::path &path);
        ~Source();
        Source(const Source &) = delete;
        Source &operator=(const Source &) = delete;
        bool Read(uint64_t place, uint8_t *at, size_t size) const;
        int descriptor;
        uint64_t size = 0;
        uint64_t sound = 0; // where it begins in a .WAV file
    };
    struct Track : CdTrack
    {
        std::shared_ptr<const Source> source;
        uint64_t place = 0;           // of its first sector in the file
        unsigned sector_bytes = 2352; // in the file
        unsigned header_bytes = 0;    // in front of the data of each sector
    };
    // From a CUE sheet: where it lies between the others, in sectors of its file
    struct Marks
    {
        bool has_gap = false;
        uint32_t gap = 0, begin = 0, silence = 0; // INDEX 00, INDEX 01, PREGAP
    };
    // What both read data with, also when the image has gone out of the drive
    struct Data
    {
        Track track;
        bool Read(uint32_t sector, uint32_t inside, uint8_t *at, size_t size) const;
    };

    explicit CdImage(const std::filesystem::path &file) : ImageDisk(file) {}
    bool ReadSheet(const std::filesystem::path &sheet, std::string &error);
    bool AddSource(const std::filesystem::path &folder, const std::string &line, std::shared_ptr<const Source> &source, std::string &error) const;
    bool AddTrack(const std::string &line, const std::shared_ptr<const Source> &source, std::string &error);
    bool PlaceTracks(std::vector<Marks> &marks, std::string &error);
    bool FindDataTrack(const std::filesystem::path &file, std::string &error);
    bool ReadVolume(std::string &error);
    static bool ReadRecord(const uint8_t *record, Entry &entry);

    std::vector<Track> tracks;
    std::shared_ptr<const Data> data;
    Entry root;
    std::string label;
    uint32_t sectors = 0;
    mutable std::map<uint32_t, std::vector<Entry>> folders; // that were read, by their first sector
};

} // namespace neo3x
