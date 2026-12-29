// SPDX-License-Identifier: GPL-2.0-or-later
// Atoms: words that stand for strings, kept in the caller's local heap. Word 8
// of the data segment is the table's address: the number of buckets, then the
// first entry of each. An entry: the next one, how often it was added, the
// length and the text.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include "cpu/bytes.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"
#include "kernel/local_heap.h"
#include "kernel/strings.h"

namespace neo3x
{

namespace
{

constexpr unsigned TableWord = 8;
constexpr uint16_t FirstStringAtom = 0xc000, UsualBuckets = 37;
constexpr unsigned NextEntry = 0, Count = 2, TextLength = 4, Text = 5;
constexpr size_t LongestText = 255;

class AtomTable
{
  public:
    explicit AtomTable(Kernel &owner) : kernel(owner), data(owner.guest.cpu.registers.ds) {}

    // Makes the table if there is none.
    uint16_t Make(uint16_t buckets)
    {
        if (Word(TableWord))
            return Word(TableWord);
        const uint32_t size = 2 + (buckets ? buckets : UsualBuckets) * 2u;
        const uint16_t table = size > 0xffff ? uint16_t(0) : LocalHeap(kernel, data).Alloc(LocalHeap::ZeroInit, uint16_t(size));
        if (table)
        {
            Set(table, buckets ? buckets : UsualBuckets);
            Set(TableWord, table);
        }
        return table;
    }

    // The place that holds the address of a text's entry, or where it goes
    unsigned Find(std::string_view text) const
    {
        unsigned hash = 0;
        for (const char c : text)
            hash = (((hash << 1 | hash >> 15) & 0xffff) + hash + ((hash >> 1 | hash << 15) & 0xffff) +
                    UpperLetter(uint8_t(c))) & 0xffff;
        const uint16_t table = Word(TableWord);
        unsigned link = table + 2u + hash % std::max<unsigned>(Word(table), 1) * 2;
        while (Word(link) && !SameText(TextOf(Word(link)), text))
            link = Word(link) + NextEntry;
        return link;
    }

    uint16_t Add(std::string_view text)
    {
        if (!Make(0))
            return 0;
        if (const uint16_t entry = Word(Find(text)))
        {
            Set(entry + Count, Word(entry + Count) + 1u);
            return AtomOf(entry);
        }
        const uint16_t entry = LocalHeap(kernel, data).Alloc(0, uint16_t(Text + text.size() + 1));
        uint8_t *const at = At(entry, unsigned(Text + text.size() + 1));
        if (!entry || !at)
            return 0;
        Store16(at + NextEntry, 0);
        Store16(at + Count, 1);
        at[TextLength] = uint8_t(text.size());
        std::memcpy(at + Text, text.data(), text.size());
        at[Text + text.size()] = 0;
        Set(Find(text), entry);
        return AtomOf(entry);
    }

    uint16_t Delete(uint16_t atom)
    {
        const uint16_t entry = EntryOf(atom);
        if (!entry)
            return atom;
        if (const uint16_t left = uint16_t(Word(entry + Count) - 1))
        {
            Set(entry + Count, left);
            return 0;
        }
        Set(Find(TextOf(entry)), Word(entry + NextEntry));
        LocalHeap(kernel, data).Free(entry);
        return 0;
    }

    // Only of an atom that is in the table
    uint16_t EntryOf(uint16_t atom) const
    {
        const uint16_t table = Word(TableWord), wanted = uint16_t(atom << 2);
        for (unsigned bucket = 0; table && bucket < Word(table); ++bucket)
            for (uint16_t entry = Word(table + 2u + bucket * 2); entry; entry = Word(entry + NextEntry))
                if (entry == wanted)
                    return entry;
        return 0;
    }
    std::string TextOf(uint16_t entry) const
    {
        const uint8_t *length = At(entry + TextLength, 1);
        const uint8_t *text = length ? At(entry + Text, *length) : nullptr;
        return text ? std::string(text, text + *length) : std::string();
    }
    static uint16_t AtomOf(uint16_t entry) { return uint16_t(FirstStringAtom | entry >> 2); }

  private:
    uint8_t *At(unsigned offset, unsigned size) const { return kernel.guest.At(FarPointer(data, offset), size); }
    uint16_t Word(unsigned offset) const { return At(offset, 2) ? Load16(At(offset, 2)) : uint16_t(0); }
    void Set(unsigned offset, unsigned value)
    {
        if (uint8_t *at = At(offset, 2))
            Store16(at, value);
    }

    Kernel &kernel;
    uint16_t data;
};

// What a name says: a number, which is its own atom ("#123", or the number in
// place of the pointer), or a text. False for neither.
bool ReadName(const Kernel &kernel, uint32_t name, uint16_t &number, std::string &text)
{
    number = 0;
    text.clear();
    if (!(name >> 16))
        number = uint16_t(name);
    else if (!kernel.guest.ReadString(name, text) || text.empty() || text.size() > LongestText)
        return false;
    else if (text[0] == '#' && text.find_first_not_of("0123456789", 1) == std::string::npos)
    {
        for (const char c : text.substr(1))
            number = uint16_t(number * 10 + (c - '0'));
        text.clear();
    }
    return !text.empty() || (number && number < FirstStringAtom);
}

uint16_t InitAtomTable(Kernel &kernel, uint16_t buckets) { return AtomTable(kernel).Make(buckets); }

uint16_t AddAtom(Kernel &kernel, uint32_t name)
{
    uint16_t number;
    std::string text;
    if (!ReadName(kernel, name, number, text))
        return 0;
    return number ? number : AtomTable(kernel).Add(text);
}

uint16_t FindAtom(Kernel &kernel, uint32_t name)
{
    uint16_t number;
    std::string text;
    if (!ReadName(kernel, name, number, text))
        return 0;
    if (number)
        return number;
    AtomTable table(kernel);
    if (!table.Make(0))
        return 0;
    const uint8_t *entry = kernel.guest.At(FarPointer(kernel.guest.cpu.registers.ds, table.Find(text)), 2);
    return entry && Load16(entry) ? AtomTable::AtomOf(Load16(entry)) : uint16_t(0);
}

uint16_t DeleteAtom(Kernel &kernel, uint16_t atom)
{
    return atom < FirstStringAtom ? uint16_t(0) : AtomTable(kernel).Delete(atom);
}

uint16_t GetAtomHandle(Kernel &, uint16_t atom) { return atom < FirstStringAtom ? uint16_t(0) : uint16_t(atom << 2); }

uint16_t GetAtomName(Kernel &kernel, uint16_t atom, uint32_t buffer, uint16_t room)
{
    std::string text;
    if (atom >= FirstStringAtom)
    {
        const AtomTable table(kernel);
        if (const uint16_t entry = table.EntryOf(atom))
            text = table.TextOf(entry);
    }
    else if (atom)
        text = "#" + std::to_string(atom);
    return kernel.guest.WriteString(buffer, text, room);
}

} // namespace

void AddAtomFunctions(Exports &table)
{
    table.Add(68, "INITATOMTABLE", InitAtomTable);
    table.Add(69, "FINDATOM", FindAtom);
    table.Add(70, "ADDATOM", AddAtom);
    table.Add(71, "DELETEATOM", DeleteAtom);
    table.Add(72, "GETATOMNAME", GetAtomName);
    table.Add(73, "GETATOMHANDLE", GetAtomHandle);
}

} // namespace neo3x
