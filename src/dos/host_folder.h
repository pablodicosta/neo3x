// SPDX-License-Identifier: GPL-2.0-or-later
// A folder of the host as a disk, where upper and lower case are the same.
// Files whose names DOS cannot have are not shown.
#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "dos/disk.h"
#include "dos/late_writer.h"

namespace neo3x
{

class HostFolder final : public Disk
{
  public:
    // With `keep`, as it is: like a disk that is write-protected
    explicit HostFolder(std::filesystem::path folder, std::string name, bool keep = false)
        : root(std::move(folder)), label(std::move(name)), is_protected(keep)
    {
    }

    // The host's file for a path. FileNotFound: only the last part is
    // missing, and `host` is what it would be called.
    DosError Locate(const std::string &path, std::filesystem::path &host) override;
    DosError Find(const std::string &path, FileInfo &info) override;
    // Does not wait for a file that is still being written.
    bool Exists(const std::string &path) override;
    DosError List(const std::string &folder, const Wanted &wanted, std::vector<FileInfo> &found) override;
    DosError Open(const std::string &path, Access access, std::shared_ptr<DiskFile> &file) override;
    std::string Label() const override { return label; }
    DiskShape Shape() const override;
    uint64_t FreeBytes() const override;
    bool IsProtected() const override { return is_protected; }

    DosError Create(const std::string &path, unsigned attributes, bool only_new, std::shared_ptr<DiskFile> &file) override;
    // The whole text of a file, old or new, without waiting for the disk. Whoever
    // uses the file before it is written waits.
    DosError WriteLater(const std::string &path, const std::string &text) override;
    void EndWriting() override { writer.End(); }
    DosError SetAttributes(const std::string &path, unsigned attributes) override;
    DosError Remove(const std::string &path) override;
    DosError Rename(const std::string &from, const std::string &to) override;
    DosError MakeDirectory(const std::string &path) override;
    DosError RemoveDirectory(const std::string &path) override;

  private:
    // Locate, for a file that may not be written yet
    DosError Look(const std::string &path, std::filesystem::path &host) const;

    const std::filesystem::path root;
    const std::string label;
    const bool is_protected;
    LateWriter writer;
};

} // namespace neo3x
