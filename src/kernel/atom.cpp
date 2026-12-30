// SPDX-License-Identifier: GPL-2.0-or-later
// Atoms: words that stand for strings, kept in the caller's local heap. Word 8
// of the data segment is the table's address: the number of buckets, then the
// first entry of each. An entry: the next one, how often it was added, the
// length and the text.
#include "kernel/atom.h"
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
constexpr unsigned MostEntries = 0x10000 / 8; // more do not fit into a segment

class AtomTable
{
  public:
    explicit AtomTable(Kernel &owner) : AtomTable(owner, owner.guest.cpu.registers.ds) {}
    AtomTable(Kernel &owner, uint16_t data_segment) : kernel(owner), data(data_segment) {}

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

    // The place that holds the address of a text's entry, or where it goes; 0 if
    // the list is damaged
    unsigned Find(std::string_view text) const
    {
        unsigned hash = 0;
        for (const char c : text)
            hash = (((hash << 1 | hash >> 15) & 0xffff) + hash + ((hash >> 1 | hash << 15) & 0xffff) +
                    UpperLetter(uint8_t(c))) & 0xffff;
        const uint16_t table = Table();
        if (!table)
            return 0;
        return Follow(table + 2u + hash % std::max<unsigned>(Word(table), 1) * 2,
                      [&](uint16_t entry) { return SameText(TextOf(entry), text); });
    }

    uint16_t Add(std::string_view text)
    {
        if (!Make(0))
            return 0;
        const unsigned link = Find(text);
        if (!link)
            return 0;
        if (const uint16_t entry = Word(link))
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
        Set(link, entry); // the end of its list, which is where it was
        return AtomOf(entry);
    }

    uint16_t Delete(uint16_t atom)
    {
        const unsigned link = LinkTo(atom);
        if (!link)
            return atom;
        const uint16_t entry = Word(link);
        if (const uint16_t left = uint16_t(Word(entry + Count) - 1))
        {
            Set(entry + Count, left);
            return 0;
        }
        Set(link, Word(entry + NextEntry));
        LocalHeap(kernel, data).Free(entry);
        return 0;
    }

    // Only of an atom that is in the table
    uint16_t EntryOf(uint16_t atom) const { return EntryAt(LinkTo(atom)); }
    uint16_t EntryOf(std::string_view text) const { return EntryAt(Find(text)); }
    std::string TextOf(uint16_t entry) const
    {
        const uint8_t *length = At(entry + TextLength, 1);
        const uint8_t *text = length ? At(entry + Text, *length) : nullptr;
        return text ? std::string(text, text + *length) : std::string();
    }
    static uint16_t AtomOf(uint16_t entry) { return uint16_t(FirstStringAtom | entry >> 2); }

  private:
    // Programs can write over the table and its lists. Whatever is part of them
    // is a fixed block of the local heap, of this size at least.
    bool IsBlock(uint16_t address, unsigned size) const
    {
        return !(address & 3) && LocalHeap(kernel, data).Size(address) >= size;
    }
    // 0 if there is none, or a damaged one
    uint16_t Table() const
    {
        const uint16_t table = Word(TableWord);
        if (!table || IsBlock(table, 2 + Word(table) * 2u))
            return table;
        kernel.ReportDamage(data, "atom table", table);
        return 0;
    }
    // The place in a list that holds the address of a wanted entry, or its end;
    // 0 if the list leads elsewhere, or round for ever.
    template <typename Wanted> unsigned Follow(unsigned link, Wanted wanted) const
    {
        for (unsigned entries = 0; entries < MostEntries; ++entries, link = Word(link) + NextEntry)
        {
            const uint16_t entry = Word(link);
            if (!entry)
                return link;
            if (!IsBlock(entry, Text))
                break;
            if (wanted(entry))
                return link;
        }
        kernel.ReportDamage(data, "atom table", link);
        return 0;
    }
    uint16_t EntryAt(unsigned link) const { return link ? Word(link) : uint16_t(0); }
    // The place that holds the address of an atom's entry; 0 if there is none
    unsigned LinkTo(uint16_t atom) const
    {
        const uint16_t table = Table(), wanted = uint16_t(atom << 2);
        for (unsigned bucket = 0; table && bucket < Word(table); ++bucket)
        {
            const unsigned link = Follow(table + 2u + bucket * 2, [&](uint16_t entry) { return entry == wanted; });
            if (!link || Word(link))
                return link;
        }
        return 0;
    }
    uint8_t *At(unsigned offset, unsigned size) const
    {
        return offset <= 0xffff ? kernel.guest.At(FarPointer(data, uint16_t(offset)), size) : nullptr;
    }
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
    const uint16_t entry = table.EntryOf(text);
    return entry ? AtomTable::AtomOf(entry) : uint16_t(0);
}

uint16_t DeleteAtom(Kernel &kernel, uint16_t atom)
{
    return atom < FirstStringAtom ? uint16_t(0) : AtomTable(kernel).Delete(atom);
}

uint16_t GetAtomHandle(Kernel &, uint16_t atom) { return atom < FirstStringAtom ? uint16_t(0) : uint16_t(atom << 2); }

uint16_t GetAtomName(Kernel &kernel, uint16_t atom, uint32_t buffer, uint16_t room)
{
    return kernel.guest.WriteString(buffer, AtomName(kernel, kernel.guest.cpu.registers.ds, atom), room);
}

} // namespace

std::string AtomName(Kernel &kernel, uint16_t data_segment, uint16_t atom)
{
    if (atom < FirstStringAtom)
        return atom ? "#" + std::to_string(atom) : "";
    const AtomTable table(kernel, data_segment);
    const uint16_t entry = table.EntryOf(atom);
    return entry ? std::string(table.TextOf(entry)) : "";
}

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
