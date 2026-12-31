// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright Andreas Horvath and the Neo98 contributors
// Adapted from Neo98's tools/host_cd_image.h; cd_image.h says what was changed for
// neo3x, and when.
#include "dos/cd_image.h"
#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <sys/types.h>
#include <system_error>
#include <unistd.h>
#include <utility>
#include <vector>
#include "cpu/bytes.h"
#include "dos/disk.h"

namespace neo3x
{

namespace fs = std::filesystem;

namespace
{

constexpr unsigned DescriptorSector = 16;

// The file in the folder with this name, in any case
fs::path InAnyCase(const fs::path &folder, std::string name)
{
    std::replace(name.begin(), name.end(), '\\', '/');
    fs::path exact = folder / name;
    std::error_code error;
    if (fs::exists(exact, error))
        return exact;
    const std::string wanted = UpperCase(exact.filename().native());
    for (const fs::directory_entry &entry : fs::directory_iterator(exact.parent_path(), error))
        if (UpperCase(entry.path().filename().native()) == wanted)
            return entry.path();
    return exact;
}

// "12:34:56", minutes, seconds and sectors
bool ParseTime(const std::string &text, uint32_t &sectors)
{
    unsigned minutes = 0, seconds = 0, rest = 0;
    if (std::sscanf(text.c_str(), "%u:%u:%u", &minutes, &seconds, &rest) != 3)
        return false;
    sectors = (minutes * 60 + seconds) * CdTrack::SectorsInSecond + rest;
    return true;
}

} // namespace

CdImage::Source::Source(const fs::path &path) : descriptor(open(path.c_str(), O_RDONLY | O_CLOEXEC))
{
    std::error_code error;
    if (descriptor >= 0)
        size = fs::file_size(path, error);
}

CdImage::Source::~Source()
{
    if (descriptor >= 0)
        close(descriptor);
}

bool CdImage::Source::Read(uint64_t place, uint8_t *at, size_t count) const
{
    return pread(descriptor, at, count, off_t(place)) == ssize_t(count);
}

bool CdImage::Data::Read(uint32_t sector, uint32_t inside, uint8_t *at, size_t size) const
{
    while (size)
    {
        sector += inside / CdTrack::DataBytes;
        inside %= CdTrack::DataBytes;
        // Without headers in between, all at once
        const size_t piece = track.sector_bytes == CdTrack::DataBytes ? size : std::min<size_t>(size, CdTrack::DataBytes - inside);
        if (sector >= track.length || !track.source->Read(track.place + uint64_t(sector) * track.sector_bytes + track.header_bytes + inside, at, piece))
            return false;
        at += piece;
        size -= piece;
        inside += uint32_t(piece);
    }
    return true;
}

std::shared_ptr<CdImage> CdImage::Read(const fs::path &file, std::string &error)
{
    std::shared_ptr<CdImage> image(new CdImage(file));
    const bool is_sheet = UpperCase(file.extension().native()) == ".CUE";
    if (!(is_sheet ? image->ReadSheet(file, error) : image->FindDataTrack(file, error)))
        return nullptr;
    const auto first = std::find_if(image->tracks.begin(), image->tracks.end(), [](const Track &track) { return !track.audio; });
    if (first == image->tracks.end())
        return image; // only sound
    image->data = std::make_shared<const Data>(Data{*first});
    return image->ReadVolume(error) ? image : nullptr;
}

// --- where the sectors are

// A single file: only the data, or whole sectors, which have a header.
bool CdImage::FindDataTrack(const fs::path &file, std::string &error)
{
    const auto source = std::make_shared<const Source>(file);
    if (source->descriptor < 0)
    {
        error = std::strerror(errno);
        return false;
    }
    static constexpr struct
    {
        unsigned sector_bytes, header_bytes;
    } ways[] = {{2048, 0}, {2352, 16}, {2352, 24}, {2448, 16}, {2448, 24}, {2336, 8}};
    for (const auto &way : ways)
    {
        char mark[5];
        if (!source->Read(uint64_t(DescriptorSector) * way.sector_bytes + way.header_bytes + 1, reinterpret_cast<uint8_t *>(mark), sizeof mark) ||
            std::string_view(mark, sizeof mark) != "CD001")
            continue;
        Track track;
        track.source = source;
        track.sector_bytes = way.sector_bytes;
        track.header_bytes = way.header_bytes;
        track.length = sectors = uint32_t(source->size / way.sector_bytes);
        tracks = {track};
        return true;
    }
    error = "there are no files in it that DOS can read (ISO 9660)";
    return false;
}

// FILE "NAME.BIN" BINARY
bool CdImage::AddSource(const fs::path &folder, const std::string &line, std::shared_ptr<const Source> &source, std::string &error) const
{
    const size_t open_quote = line.find('"'), close_quote = line.rfind('"');
    std::string name, kind;
    if (open_quote != close_quote)
    {
        name = line.substr(open_quote + 1, close_quote - open_quote - 1);
        std::istringstream(line.substr(close_quote + 1)) >> kind;
    }
    else
        std::istringstream(line) >> name >> name >> kind;
    const fs::path path = InAnyCase(folder, name);
    const auto found = std::make_shared<Source>(path);
    if (found->descriptor < 0)
    {
        error = "it names " + path.string() + ": " + std::strerror(errno);
        return false;
    }
    if (UpperCase(kind) == "WAVE")
    {
        // The sound begins behind the word "data" and its length.
        std::vector<uint8_t> start(std::min<uint64_t>(found->size, 4096));
        const std::string_view mark = "data";
        found->Read(0, start.data(), start.size());
        const auto at = std::search(start.begin(), start.end(), mark.begin(), mark.end());
        const bool right = start.size() > 44 && Load16(&start[22]) == 2 && Load32(&start[24]) == 44100 && Load16(&start[34]) == 16;
        if (at == start.end() || !right)
        {
            error = path.string() + " is no .WAV file with the sound of a CD: 44100 Hz, 16 bits, stereo";
            return false;
        }
        found->sound = uint64_t(at - start.begin()) + mark.size() + 4;
    }
    else if (UpperCase(kind) != "BINARY")
    {
        error = path.string() + " is a file of the kind " + kind + "; only BINARY and WAVE can be read";
        return false;
    }
    source = found;
    return true;
}

// TRACK 02 AUDIO
bool CdImage::AddTrack(const std::string &line, const std::shared_ptr<const Source> &source, std::string &error)
{
    static constexpr struct
    {
        const char *name;
        unsigned sector_bytes, header_bytes;
    } modes[] = {{"AUDIO", 2352, 0}, {"MODE1/2048", 2048, 0}, {"MODE1/2352", 2352, 16}, {"MODE2/2336", 2336, 8}, {"MODE2/2352", 2352, 24}};
    std::string word, mode;
    Track track;
    std::istringstream(line) >> word >> track.number >> mode;
    const auto *const known = std::find_if(std::begin(modes), std::end(modes), [&](const auto &one) { return UpperCase(mode) == one.name; });
    if (!source || known == std::end(modes))
    {
        error = !source ? "a track comes before the name of a file" : "a track is of the kind " + mode + ", which cannot be read";
        return false;
    }
    track.source = source;
    track.audio = known == modes;
    track.sector_bytes = known->sector_bytes;
    track.header_bytes = known->header_bytes;
    tracks.push_back(std::move(track));
    return true;
}

bool CdImage::ReadSheet(const fs::path &sheet, std::string &error)
{
    std::ifstream file(sheet);
    if (!file)
    {
        error = std::strerror(errno);
        return false;
    }
    std::vector<Marks> marks;
    std::shared_ptr<const Source> source;
    for (std::string line; std::getline(file, line);)
    {
        std::istringstream words(line);
        std::string command, first, second;
        words >> command >> first >> second;
        command = UpperCase(command);
        if (command == "FILE" && !AddSource(sheet.parent_path(), line, source, error))
            return false;
        if (command == "TRACK")
        {
            if (!AddTrack(line, source, error))
                return false;
            marks.emplace_back();
        }
        if (marks.empty())
            continue;
        Marks &last = marks.back();
        bool good = true;
        if (command == "PREGAP")
            good = ParseTime(first, last.silence);
        else if (command == "INDEX" && first == "00")
            good = last.has_gap = ParseTime(second, last.gap);
        else if (command == "INDEX" && first == "01")
            good = ParseTime(second, last.begin);
        if (!good)
        {
            error = "this line has no time: " + line;
            return false;
        }
    }
    return PlaceTracks(marks, error);
}

// Each track goes to the beginning of the next one in the same file, or to the
// end of the file. What is in front of INDEX 01 lies between the tracks.
bool CdImage::PlaceTracks(std::vector<Marks> &marks, std::string &error)
{
    if (tracks.empty())
    {
        error = "it names no track";
        return false;
    }
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        Track &track = tracks[i];
        track.place = track.source->sound + uint64_t(marks[i].begin) * track.sector_bytes;
        uint64_t end = track.source->size;
        if (i + 1 < tracks.size() && tracks[i + 1].source == track.source)
            end = track.source->sound + uint64_t(marks[i + 1].has_gap ? marks[i + 1].gap : marks[i + 1].begin) * track.sector_bytes;
        if (end < track.place)
        {
            error = "track " + std::to_string(track.number) + " ends before it begins";
            return false;
        }
        track.length = uint32_t((end - track.place) / track.sector_bytes);
        if (i) // the first track begins at 0; its gap is in front of that
            sectors += marks[i].silence + (marks[i].has_gap ? marks[i].begin - marks[i].gap : 0);
        track.start = sectors;
        sectors += track.length;
    }
    return true;
}

std::vector<CdTrack> CdImage::Tracks() const { return {tracks.begin(), tracks.end()}; }

bool CdImage::ReadSound(uint32_t sector, uint8_t *at) const
{
    const auto track = std::find_if(tracks.begin(), tracks.end(),
                                    [&](const Track &one) { return one.audio && sector >= one.start && sector < one.start + one.length; });
    return track != tracks.end() && track->source->Read(track->place + uint64_t(sector - track->start) * CdTrack::SectorBytes, at, CdTrack::SectorBytes);
}

bool CdImage::ReadSectors(uint32_t first, uint32_t count, uint8_t *at) const
{
    return data && data->Read(first, 0, at, size_t(count) * CdTrack::DataBytes);
}

DiskShape CdImage::Shape() const
{
    DiskShape shape;
    shape.sector_size = CdTrack::DataBytes;
    shape.sectors = sectors;
    return shape;
}

// --- the files

bool CdImage::ReadVolume(std::string &error)
{
    constexpr unsigned Root = 156, LabelPlace = 40, LabelLength = 11;
    std::vector<uint8_t> descriptor(CdTrack::DataBytes);
    if (!data->Read(DescriptorSector, 0, descriptor.data(), descriptor.size()) || std::memcmp(&descriptor[1], "CD001", 5) != 0 ||
        !ReadRecord(&descriptor[Root], root) || !(root.attributes & Directory))
    {
        error = "there are no files in its data track that DOS can read (ISO 9660)";
        return false;
    }
    label.assign(reinterpret_cast<const char *>(&descriptor[LabelPlace]), LabelLength);
    label.erase(label.find_last_not_of(std::string_view(" \0", 2)) + 1);
    return true;
}

// The record of a file in its folder
bool CdImage::ReadRecord(const uint8_t *record, Entry &entry)
{
    constexpr unsigned FixedSize = 33;
    constexpr uint8_t IsHidden = 1, IsFolder = 2;
    const unsigned length = record[32];
    if (record[0] < FixedSize + length || !length)
        return false;
    entry = {};
    entry.first = Load32(record + 2);
    entry.size = Load32(record + 10);
    const uint8_t *const date = record + 18; // the year since 1900, month, day, hour, minute, second
    if (date[0] >= 80)
        entry.time = {uint16_t(date[3] << 11 | date[4] << 5 | date[5] / 2), uint16_t((date[0] - 80) << 9 | date[1] << 5 | date[2])};
    entry.attributes = (record[25] & IsFolder ? unsigned(Directory) : unsigned(ReadOnly)) | (record[25] & IsHidden ? unsigned(Hidden) : 0U);
    std::string_view name(reinterpret_cast<const char *>(record + FixedSize), length);
    name = name.substr(0, name.find(';')); // the version
    return record[FixedSize] <= 1 || ShortName(name, entry.name); // 0 and 1 are the folder itself and the one above
}

std::vector<ImageDisk::Entry> CdImage::Entries(const Entry &folder) const
{
    constexpr uint32_t LargestFolder = 16U << 20;
    const auto [known, is_new] = folders.try_emplace(folder.first);
    if (!is_new)
        return known->second;
    std::vector<uint8_t> all(std::min(folder.size, LargestFolder));
    if (!data || !data->Read(folder.first, 0, all.data(), all.size()))
        return {};
    for (size_t at = 0; at + 34 <= all.size();)
    {
        const unsigned length = all[at];
        if (!length) // no record reaches over the end of a sector
        {
            at = (at / CdTrack::DataBytes + 1) * CdTrack::DataBytes;
            continue;
        }
        Entry entry;
        if (at + length <= all.size() && ReadRecord(&all[at], entry) && !entry.name.empty())
            known->second.push_back(std::move(entry));
        at += length;
    }
    return known->second;
}

ImageFile::Copy CdImage::CopyOf(const Entry &file) const
{
    return [from = data, first = file.first](uint32_t offset, uint8_t *at, size_t size) { return from->Read(first, offset, at, size); };
}

} // namespace neo3x
