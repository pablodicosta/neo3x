// SPDX-License-Identifier: GPL-2.0-or-later
// Settings files (.INI): WIN.INI and the private ones. Like KRNL386 it keeps a
// copy of WIN.INI and of the private file used last, and writes at once.
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace neo3x
{

class Kernel;

class Settings
{
  public:
    explicit Settings(Kernel &owner) : kernel(owner) {}

    // The place of a file as a program names it: without a directory it is in
    // C:\WINDOWS. Empty if the name is bad.
    std::string PathOf(std::string_view name) const;

    std::optional<std::string> Value(const std::string &path, std::string_view section, std::string_view key);
    // The names of a section's keys; none if there is no such section.
    std::optional<std::vector<std::string>> Keys(const std::string &path, std::string_view section);
    // Without a value: removes the key; without a key: the whole section.
    bool Write(const std::string &path, std::string_view section, const std::optional<std::string> &key,
               const std::optional<std::string> &value);
    // The next use reads the file again.
    void Forget(const std::string &path);

    // As a value is read: without blanks behind it and quotes around it.
    static std::string Clean(std::string_view text);

  private:
    struct Copy
    {
        std::string path; // empty: nothing is in it
        bool exists = false;
        std::vector<std::string> lines; // with their ends
        std::string on_disk;            // the whole text; the lines may have lost blanks
    };
    Copy &Open(const std::string &path);
    bool Save(Copy &copy) const;

    Kernel &kernel;
    Copy windows, last;
};

} // namespace neo3x
