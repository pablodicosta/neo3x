// SPDX-License-Identifier: GPL-2.0-or-later
// KERNEL's functions for strings and memory.
#include "kernel/strings.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/ldt.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"

namespace neo3x
{

std::string UpperText(std::string_view text)
{
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(), [](char c) { return char(UpperLetter(uint8_t(c))); });
    return result;
}

bool SameText(std::string_view a, std::string_view b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [](char x, char y) { return UpperLetter(uint8_t(x)) == UpperLetter(uint8_t(y)); });
}

namespace
{

// AnsiUpper and AnsiLower know three more pairs than names of files, modules
// and atoms do.
constexpr struct
{
    uint8_t upper, lower;
} MorePairs[] = {{0x8a, 0x9a}, {0x8c, 0x9c}, {0x9f, 0xff}};

uint8_t AnsiUpperLetter(uint8_t c)
{
    for (const auto &pair : MorePairs)
        if (c == pair.lower)
            return pair.upper;
    return UpperLetter(c);
}

uint8_t AnsiLowerLetter(uint8_t c)
{
    for (const auto &pair : MorePairs)
        if (c == pair.upper)
            return pair.lower;
    return LowerLetter(c);
}

// A letter in place of the pointer, or a string, changed in place
uint32_t Convert(Kernel &kernel, uint32_t text, uint8_t (*convert)(uint8_t))
{
    if (!(text >> 16))
        return convert(uint8_t(text));
    for (uint32_t at = text;; ++at)
    {
        uint8_t *const letter = kernel.guest.At(at, 1);
        if (!letter || !*letter)
            return text;
        *letter = convert(*letter);
    }
}

uint32_t AnsiUpper(Kernel &kernel, uint32_t text) { return Convert(kernel, text, AnsiUpperLetter); }
uint32_t AnsiLower(Kernel &kernel, uint32_t text) { return Convert(kernel, text, AnsiLowerLetter); }

uint32_t AnsiNext(Kernel &kernel, uint32_t text)
{
    const uint8_t *at = kernel.guest.At(text, 1);
    return at && *at ? text + 1 : text;
}

uint32_t AnsiPrev(Kernel &, uint32_t start, uint32_t text)
{
    return (text & 0xffff) > (start & 0xffff) ? text - 1 : start;
}

uint16_t Compare(Kernel &kernel, uint32_t first, uint32_t second)
{
    std::string a, b;
    kernel.guest.ReadString(first, a);
    kernel.guest.ReadString(second, b);
    const auto lower = [](std::string &text) {
        std::transform(text.begin(), text.end(), text.begin(), [](char c) { return char(LowerLetter(uint8_t(c))); });
    };
    lower(a);
    lower(b);
    const int order = a.compare(b);
    return order < 0 ? uint16_t(0xffff) : uint16_t(order > 0);
}

// Writes a string whole or not at all.
bool Put(const Kernel &kernel, uint32_t to, const std::string &text)
{
    uint8_t *const at = kernel.guest.At(to, uint32_t(text.size()) + 1);
    if (at)
        std::memcpy(at, text.c_str(), text.size() + 1);
    return at;
}

uint32_t Copy(Kernel &kernel, uint32_t to, uint32_t from)
{
    std::string text;
    return kernel.guest.ReadString(from, text) && Put(kernel, to, text) ? to : 0;
}

uint32_t Append(Kernel &kernel, uint32_t to, uint32_t from)
{
    std::string text, more;
    return kernel.guest.ReadString(to, text) && kernel.guest.ReadString(from, more) && Put(kernel, to, text + more) ? to : 0;
}

uint32_t CopyPart(Kernel &kernel, uint32_t to, uint32_t from, uint16_t room)
{
    std::string text;
    if (!room || (!kernel.guest.ReadString(from, text, room) && text.size() < room))
        return 0;
    return Put(kernel, to, text.substr(0, room - 1u)) ? to : 0;
}

uint16_t Length(Kernel &kernel, uint32_t text)
{
    std::string found;
    return kernel.guest.ReadString(text, found) ? uint16_t(found.size()) : uint16_t(0);
}

uint16_t IsDbcsLeadByte(Kernel &, uint16_t) { return 0; }

// Across the 64 KB of a selector the next one goes on.
uint32_t Forward(uint32_t pointer, uint32_t distance)
{
    const uint32_t offset = (pointer & 0xffff) + distance;
    return FarPointer(uint16_t((pointer >> 16) + (offset >> 16) * 8), offset & 0xffff);
}

void HugeCopy(Kernel &kernel, uint32_t to, uint32_t from, uint32_t count)
{
    // Read everything first, so that the two may overlap.
    std::vector<uint8_t> bytes;
    const auto pieces = [&](uint32_t start, auto use) {
        for (uint32_t done = 0; done < count;)
        {
            const uint32_t at = Forward(start, done), size = std::min(count - done, 0x10000 - (at & 0xffff));
            uint8_t *const memory = kernel.guest.At(at, size);
            if (!memory)
                return;
            use(memory, done, size);
            done += size;
        }
    };
    pieces(from, [&](const uint8_t *memory, uint32_t, uint32_t size) { bytes.insert(bytes.end(), memory, memory + size); });
    if (bytes.size() == count)
        pieces(to, [&](uint8_t *memory, uint32_t done, uint32_t size) { std::copy_n(&bytes[done], size, memory); });
}

// --- Checks of pointers

enum class Access
{
    Read,
    Write
};

uint16_t IsBad(const Kernel &kernel, uint32_t pointer, uint32_t size, Access access)
{
    if (!size)
        return 0;
    const Segment *segment = kernel.guest.ldt.Find(uint16_t(pointer >> 16));
    if (!segment || !kernel.guest.At(pointer, size))
        return 1;
    return access == Access::Write ? segment->code || !segment->writable : segment->code && !segment->readable;
}

uint16_t IsBadReadPtr(Kernel &kernel, uint32_t pointer, uint16_t size) { return IsBad(kernel, pointer, size, Access::Read); }
uint16_t IsBadWritePtr(Kernel &kernel, uint32_t pointer, uint16_t size)
{
    return IsBad(kernel, pointer, size, Access::Write);
}
uint16_t IsBadHugeReadPtr(Kernel &kernel, uint32_t pointer, uint32_t size)
{
    return IsBad(kernel, pointer, size, Access::Read);
}
uint16_t IsBadHugeWritePtr(Kernel &kernel, uint32_t pointer, uint32_t size)
{
    return IsBad(kernel, pointer, size, Access::Write);
}

uint16_t IsBadCodePtr(Kernel &kernel, uint32_t pointer)
{
    const Segment *segment = kernel.guest.ldt.Find(uint16_t(pointer >> 16));
    return !segment || !segment->code || (pointer & 0xffff) > segment->limit;
}

// The zero has to come within the first `most` bytes; FFFFh is no limit.
uint16_t IsBadStringPtr(Kernel &kernel, uint32_t pointer, uint16_t most)
{
    std::string text;
    return !kernel.guest.ReadString(pointer, text, most == 0xffff ? 0x10000 : most);
}

} // namespace

void AddStringFunctions(Exports &table)
{
    table.Add(77, "RESERVED1", AnsiNext);
    table.Add(78, "RESERVED2", AnsiPrev);
    table.Add(79, "RESERVED3", AnsiUpper);
    table.Add(80, "RESERVED4", AnsiLower);
    table.Add(87, "RESERVED5", Compare);
    table.Add(88, "LSTRCPY", Copy);
    table.Add(89, "LSTRCAT", Append);
    table.Add(90, "LSTRLEN", Length);
    table.Add(207, "ISDBCSLEADBYTE", IsDbcsLeadByte);
    table.Add(334, "ISBADREADPTR", IsBadReadPtr);
    table.Add(335, "ISBADWRITEPTR", IsBadWritePtr);
    table.Add(336, "ISBADCODEPTR", IsBadCodePtr);
    table.Add(337, "ISBADSTRINGPTR", IsBadStringPtr);
    table.Add(346, "ISBADHUGEREADPTR", IsBadHugeReadPtr);
    table.Add(347, "ISBADHUGEWRITEPTR", IsBadHugeWritePtr);
    table.Add(348, "HMEMCPY", HugeCopy);
    table.Add(353, "LSTRCPYN", CopyPart);
}

} // namespace neo3x
