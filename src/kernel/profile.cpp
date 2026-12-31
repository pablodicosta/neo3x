// SPDX-License-Identifier: GPL-2.0-or-later
#include "kernel/profile.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "dos/disk.h"
#include "dos/files.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"
#include "kernel/strings.h"

namespace neo3x
{

namespace
{

constexpr const char *WinIni = "C:\\WINDOWS\\WIN.INI";
constexpr const char *Blanks = " \t";
constexpr const char *BlanksAndEnd = " \t\r\n";
constexpr const char *LineEnd = "\r\n";
constexpr char EndOfFile = 0x1a;

std::string_view TrimEnd(std::string_view text) { return text.substr(0, text.find_last_not_of(Blanks) + 1); }
std::string_view Trim(std::string_view text)
{
    text = TrimEnd(text);
    return text.substr(std::min(text.find_first_not_of(Blanks), text.size()));
}

bool IsBlank(const std::string &line) { return line.find_first_not_of(BlanksAndEnd) == std::string::npos; }
bool IsHeader(const std::string &line) { return line[0] == '[' && line.find(']') != std::string::npos; }

// Without the blanks at its start and around its first equal sign.
std::string Normal(std::string_view line)
{
    line.remove_prefix(std::min(line.find_first_not_of(Blanks), line.size()));
    const size_t equal = line.find('=');
    if (line.empty() || line[0] == '[' || equal == std::string_view::npos)
        return std::string(line);
    const std::string_view value = line.substr(equal + 1);
    return std::string(TrimEnd(line.substr(0, equal))) + "=" +
           std::string(value.substr(std::min(value.find_first_not_of(Blanks), value.size())));
}

std::string_view KeyOf(const std::string &line)
{
    const size_t equal = line.find('=');
    return equal == std::string::npos ? std::string_view() : std::string_view(line).substr(0, equal);
}

struct Range
{
    size_t header, end; // the lines from the header to before the next one
    bool found;
};
Range FindSection(const std::vector<std::string> &lines, std::string_view name)
{
    const auto header = std::find_if(lines.begin(), lines.end(), [&](const std::string &line) {
        return IsHeader(line) && SameText(std::string_view(line).substr(1, line.find(']') - 1), name);
    });
    if (header == lines.end())
        return {0, 0, false};
    const auto end = std::find_if(header + 1, lines.end(), IsHeader);
    return {size_t(header - lines.begin()), size_t(end - lines.begin()), true};
}

size_t FindKey(const std::vector<std::string> &lines, const Range &section, std::string_view key)
{
    for (size_t i = section.header + 1; i < section.end; ++i)
        if (lines[i].find('=') != std::string::npos && SameText(KeyOf(lines[i]), key))
            return i;
    return section.end;
}

// Puts lines behind the last one of `begin`..`end` that is not blank. If the
// file did not end with a line end, it still does not.
void Insert(std::vector<std::string> &lines, size_t begin, size_t end, std::vector<std::string> added)
{
    while (end > begin && IsBlank(lines[end - 1]))
        --end;
    if (end && lines[end - 1].back() != '\n')
    {
        lines[end - 1] += LineEnd;
        added.back().resize(added.back().size() - std::strlen(LineEnd));
    }
    lines.insert(lines.begin() + long(end), added.begin(), added.end());
}

} // namespace

std::string Settings::Clean(std::string_view text)
{
    text = TrimEnd(text.substr(0, text.find('\0')));
    if (text.size() > 1 && (text[0] == '"' || text[0] == '\'') && text.front() == text.back())
        text = text.substr(1, text.size() - 2);
    return std::string(text);
}

std::string Settings::PathOf(std::string_view name) const
{
    const bool whole = name.find_first_of("\\/:") != std::string_view::npos;
    DosError error;
    const std::string path =
        kernel.dos.FullPathOf(whole ? std::string(name) : std::string(Kernel::WindowsDirectory) + "\\" + std::string(name), error);
    return error || name.empty() ? "" : path;
}

void Settings::Forget(const std::string &path)
{
    for (Copy *copy : {&windows, &last})
        if (copy->path == path)
            *copy = {};
}

Settings::Copy &Settings::Open(const std::string &path)
{
    Copy &copy = path == WinIni ? windows : last;
    const bool exists = !path.empty() && kernel.dos.files.Exists(path);
    if (copy.path == path && copy.exists == exists)
        return copy;
    copy = {path, exists, {}, {}};
    if (!exists)
        return copy;
    const std::vector<uint8_t> contents = kernel.dos.files.Contents(path);
    std::string text(contents.begin(), contents.end());
    copy.on_disk = text;
    if (!text.empty() && text.back() == EndOfFile)
        text.pop_back();
    for (size_t at = 0; at < text.size();)
    {
        const size_t end = std::min(text.find('\n', at), text.size() - 1) + 1;
        copy.lines.push_back(Normal(std::string_view(text).substr(at, end - at)));
        at = end;
    }
    // A last line of nothing but blanks is gone.
    if (!copy.lines.empty() && copy.lines.back().empty())
        copy.lines.pop_back();
    return copy;
}

bool Settings::Save(Copy &copy) const
{
    std::string text;
    for (const std::string &line : copy.lines)
        text += line;
    if (copy.exists && text == copy.on_disk)
        return true;
    if (kernel.dos.files.WriteLater(copy.path, text))
        return false;
    if (!copy.exists)
        kernel.TellFileChange(0x3c00, copy.path);
    copy.exists = true;
    copy.on_disk = std::move(text);
    return true;
}

std::optional<std::string> Settings::Value(const std::string &path, std::string_view section, std::string_view key)
{
    const std::vector<std::string> &lines = Open(path).lines;
    const Range range = FindSection(lines, Trim(section));
    const size_t line = range.found ? FindKey(lines, range, Trim(key)) : range.end;
    if (line == range.end)
    {
        const auto answer = assumed.find({UpperText(Trim(section)), UpperText(Trim(key))});
        return answer != assumed.end() && path == PathOf("SYSTEM.INI") ? std::optional(answer->second) : std::nullopt;
    }
    const std::string_view text = lines[line];
    return Clean(text.substr(0, text.find_last_not_of(LineEnd) + 1).substr(text.find('=') + 1));
}

void Settings::Assume(const std::string &section, const std::string &key, const std::string &value)
{
    assumed[{UpperText(section), UpperText(key)}] = value;
}

std::optional<std::vector<std::string>> Settings::Keys(const std::string &path, std::string_view section)
{
    const std::vector<std::string> &lines = Open(path).lines;
    const Range range = FindSection(lines, Trim(section));
    if (!range.found)
        return std::nullopt;
    std::vector<std::string> keys;
    for (size_t i = range.header + 1; i < range.end; ++i)
        if (const std::string_view key = KeyOf(lines[i]); !key.empty() && key[0] != ';')
            keys.emplace_back(key);
    return keys;
}

bool Settings::Write(const std::string &path, std::string_view section, const std::optional<std::string> &key,
                     const std::optional<std::string> &value)
{
    Copy &copy = Open(path);
    std::vector<std::string> &lines = copy.lines;
    const std::vector<std::string> before = lines;
    section = TrimEnd(section);
    const Range range = FindSection(lines, section);
    if (!key)
        lines.erase(lines.begin() + long(range.header), lines.begin() + long(range.end));
    else
    {
        const std::string name(TrimEnd(*key));
        const size_t line = range.found ? FindKey(lines, range, name) : range.end;
        const bool found = line != range.end;
        if (!value)
        {
            if (found)
                lines.erase(lines.begin() + long(line));
        }
        else
        {
            const auto control = std::find_if(value->begin(), value->end(), [](char c) { return uint8_t(c) < ' '; });
            const std::string text(TrimEnd(std::string_view(value->data(), size_t(control - value->begin()))));
            const std::string added = name + "=" + text + LineEnd;
            if (found)
            {
                const std::string old = lines[line];
                lines[line] = std::string(KeyOf(old)) + "=" + text + old.substr(old.find_last_not_of(LineEnd) + 1);
            }
            else if (range.found)
                Insert(lines, range.header + 1, range.end, {added});
            else
            {
                std::vector<std::string> both = {"[" + std::string(section) + "]" + LineEnd, added};
                if (!std::all_of(lines.begin(), lines.end(), IsBlank))
                    both.insert(both.begin(), LineEnd);
                Insert(lines, 0, lines.size(), both);
            }
        }
    }
    if ((copy.exists && lines == before) || Save(copy))
        return true;
    copy = {};
    return false;
}

namespace
{

// A text argument: none for a null pointer. `bad` if it is needed or points
// to nothing.
std::optional<std::string> TextAt(const Kernel &kernel, uint32_t pointer, bool &bad, bool needed = false)
{
    std::string text;
    if (pointer && kernel.guest.ReadString(pointer, text))
        return text;
    bad = bad || pointer || needed;
    return std::nullopt;
}

// Empty for a bad name
std::string FileAt(const Kernel &kernel, uint32_t pointer)
{
    bool bad = false;
    return kernel.settings->PathOf(TextAt(kernel, pointer, bad).value_or(""));
}

// The names of all keys, each with a zero behind it, and one more zero; the
// result does not count the last. Without enough room it is cut so that two
// zeros are at the end.
uint16_t WriteList(const Kernel &kernel, const std::vector<std::string> &names, uint32_t buffer, uint32_t room)
{
    std::string text;
    for (const std::string &name : names)
        text += name + '\0';
    uint32_t count = uint32_t(text.size());
    text += '\0';
    if (room < count + 2)
    {
        if (room < 3)
            return 0;
        text.resize(room - 1);
        text[room - 3] = text[room - 2] = 0;
        count = room - 2;
    }
    uint8_t *const at = kernel.guest.At(buffer, uint32_t(text.size()));
    if (!at)
        return 0;
    std::copy(text.begin(), text.end(), at);
    return uint16_t(count);
}

uint16_t GetString(Kernel &kernel, uint32_t section_at, uint32_t key_at, uint32_t default_at, uint32_t buffer, uint16_t size,
                   const std::string &path)
{
    const uint32_t room = size ? size : 0x10000; // 0 is no limit
    bool bad = path.empty();
    const auto section = TextAt(kernel, section_at, bad, true), key = TextAt(kernel, key_at, bad),
               otherwise = TextAt(kernel, default_at, bad);
    if (bad || !section)
        return kernel.guest.WriteString(buffer, "", room);
    if (!key)
    {
        if (const auto keys = kernel.settings->Keys(path, *section))
            return WriteList(kernel, *keys, buffer, room);
    }
    else if (const auto value = kernel.settings->Value(path, *section, *key))
        return kernel.guest.WriteString(buffer, *value, room);
    return otherwise ? kernel.guest.WriteString(buffer, Settings::Clean(*otherwise), room) : uint16_t(0);
}

// "-5", "0x1F", "42abc"; anything else is 0.
uint16_t Number(std::string_view text)
{
    size_t at = std::min(text.find_first_not_of(Blanks), text.size());
    const auto next_is = [&](char c) {
        const bool is = at < text.size() && LowerLetter(uint8_t(text[at])) == uint8_t(c);
        at += is;
        return is;
    };
    bool minus = next_is('-');
    unsigned base = 10, number = 0;
    if (at + 1 < text.size() && text[at] == '0' && LowerLetter(uint8_t(text[at + 1])) == 'x')
        ++at;
    if (next_is('x'))
        base = 16;
    minus = next_is('-') || minus;
    for (; at < text.size(); ++at)
    {
        const uint8_t c = LowerLetter(uint8_t(text[at]));
        const unsigned digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' ? c - 'a' + 10u : base;
        if (digit >= base)
            break;
        number = number * base + digit;
    }
    return uint16_t(minus ? 0u - number : number);
}

uint16_t GetInt(Kernel &kernel, uint32_t section_at, uint32_t key_at, uint16_t otherwise, const std::string &path)
{
    bool bad = path.empty();
    const auto section = TextAt(kernel, section_at, bad, true), key = TextAt(kernel, key_at, bad, true);
    if (bad || !section || !key)
        return 0;
    const auto value = kernel.settings->Value(path, *section, *key);
    return value ? Number(*value) : otherwise;
}

uint16_t WriteString(Kernel &kernel, uint32_t section_at, uint32_t key_at, uint32_t value_at, const std::string &path)
{
    bool bad = path.empty();
    const auto section = TextAt(kernel, section_at, bad), key = TextAt(kernel, key_at, bad),
               value = TextAt(kernel, value_at, bad);
    if (bad)
        return 0;
    if (section)
        return kernel.settings->Write(path, *section, key, value);
    if (!key)
        kernel.settings->Forget(path);
    return 0;
}

uint16_t GetPrivateProfileInt(Kernel &kernel, uint32_t section, uint32_t key, uint16_t otherwise, uint32_t file)
{
    return GetInt(kernel, section, key, otherwise, FileAt(kernel, file));
}
uint16_t GetPrivateProfileString(Kernel &kernel, uint32_t section, uint32_t key, uint32_t otherwise, uint32_t buffer,
                                 uint16_t size, uint32_t file)
{
    return GetString(kernel, section, key, otherwise, buffer, size, FileAt(kernel, file));
}
uint16_t WritePrivateProfileString(Kernel &kernel, uint32_t section, uint32_t key, uint32_t value, uint32_t file)
{
    return WriteString(kernel, section, key, value, FileAt(kernel, file));
}

uint16_t GetProfileInt(Kernel &kernel, uint32_t section, uint32_t key, uint16_t otherwise)
{
    return GetInt(kernel, section, key, otherwise, WinIni);
}
uint16_t GetProfileString(Kernel &kernel, uint32_t section, uint32_t key, uint32_t otherwise, uint32_t buffer, uint16_t size)
{
    return GetString(kernel, section, key, otherwise, buffer, size, WinIni);
}
uint16_t WriteProfileString(Kernel &kernel, uint32_t section, uint32_t key, uint32_t value)
{
    return WriteString(kernel, section, key, value, WinIni);
}

void WriteOutProfiles(Kernel &) {} // every change is written at once

} // namespace

void AddProfileFunctions(Exports &table)
{
    table.Add(57, "GETPROFILEINT", GetProfileInt);
    table.Add(58, "GETPROFILESTRING", GetProfileString);
    table.Add(59, "WRITEPROFILESTRING", WriteProfileString);
    table.Add(127, "GETPRIVATEPROFILEINT", GetPrivateProfileInt);
    table.Add(128, "GETPRIVATEPROFILESTRING", GetPrivateProfileString);
    table.Add(129, "WRITEPRIVATEPROFILESTRING", WritePrivateProfileString);
    table.Add(315, "WRITEOUTPROFILES", WriteOutProfiles);
}

} // namespace neo3x
