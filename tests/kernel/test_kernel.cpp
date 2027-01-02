// SPDX-License-Identifier: GPL-2.0-or-later
// Tests of parts of KERNEL and DOS alone: the heaps under random use, and the
// files of drive C:. What programs see is tested by the programs here, which
// test_kernel.py runs.
#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <stdlib.h>
#include <string>
#include <sys/types.h>
#include <thread>
#include <time.h>
#include <unistd.h>
#include <utility>
#include <vector>
#include "check.h"
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "cpu/memory.h"
#include "cpu/native_cpu.h"
#include "dos/disk.h"
#include "dos/dos.h"
#include "dos/files.h"
#include "dos/floppy_image.h"
#include "dos/host_folder.h"
#include "kernel/global_heap.h"
#include "kernel/kernel.h"
#include "kernel/local_heap.h"

using namespace neo3x;
namespace fs = std::filesystem;

namespace
{

// The test's own folder, removed at the end
struct Folder
{
    fs::path path;
    Folder()
    {
        std::string name = (fs::temp_directory_path() / "neo3x-test-XXXXXX").string();
        CHECK(mkdtemp(name.data()));
        path = name;
    }
    ~Folder() { fs::remove_all(path); }
};

void Create(Guest &guest)
{
    std::string error;
    CHECK_MESSAGE(guest.Create(error), error);
}

// Contents that say which block they belong to
struct Pattern
{
    uint32_t seed = 0, length = 0;
    uint8_t At(uint32_t i) const { return uint8_t((seed * 2654435761u + i * 31) >> 11); }
    void Write(uint8_t *to, uint32_t size)
    {
        length = size;
        for (uint32_t i = 0; i < size; ++i)
            to[i] = At(i);
    }
    bool IsAt(const uint8_t *from, uint32_t size) const
    {
        size = std::min(size, length);
        for (uint32_t i = 0; i < size; i += 1 + size / 64) // a sample: this runs often
            if (from[i] != At(i))
                return false;
        return !size || from[size - 1] == At(size - 1);
    }
};

// --- the global heap

struct Held
{
    Pattern pattern;
    uint32_t address = 0; // of one that must not move
    bool still = false;
};

void CheckGlobalHeap(const GlobalHeap &heap, const Guest &guest, const std::map<uint16_t, Held> &held)
{
    std::map<uint32_t, uint32_t> places;
    for (const auto &[handle, one] : held)
    {
        const GlobalHeap::Block *block = heap.Find(handle);
        CHECK(block);
        if (!block->size)
        {
            CHECK(block->discardable);
            CHECK(!guest.ldt.Find(block->selector)->present);
            continue;
        }
        places[block->address] = block->size;
        const Segment *segment = guest.ldt.Find(block->selector);
        CHECK(segment && segment->present);
        EQUAL(segment->base, block->address);
        EQUAL(segment->limit, block->size - 1);
        CHECK(one.pattern.IsAt(heap.Data(*block), block->size));
        if (one.still)
            EQUAL(block->address, one.address);
    }
    uint32_t end = 0;
    for (const auto &[address, size] : places)
    {
        CHECK(address >= end);
        end = address + size;
    }
    CHECK(end <= GuestMemory::Size);
}

void UseGlobalHeap(bool move_always)
{
    Guest guest;
    Create(guest);
    GlobalHeap heap(guest);
    heap.move_always = move_always;
    std::mt19937 random(move_always ? 1 : 2);
    const auto below = [&](uint32_t n) { return uint32_t(random() % n); };
    std::map<uint16_t, Held> held;
    const auto fill = [&](GlobalHeap::Block &block, Held &one) {
        one.pattern.seed = uint32_t(random());
        one.pattern.Write(heap.Data(block), block.size);
        one.still = !block.moveable || block.locks;
        one.address = block.address;
    };
    const unsigned steps = move_always ? 400 : 4000; // moving everything takes long
    for (unsigned step = 0; step < steps; ++step)
    {
        auto chosen = held.begin();
        if (!held.empty())
            std::advance(chosen, below(uint32_t(held.size())));
        GlobalHeap::Block *block = held.empty() ? nullptr : heap.Find(chosen->first);
        switch (held.size() < 20 ? 0 : below(7))
        {
        case 0:
        case 1:
        {
            const uint32_t size = below(20) ? 1 + below(below(4) ? 5000 : 400000) : 3000000;
            const unsigned flags = below(4) ? GlobalHeap::Moveable | (below(2) ? unsigned(GlobalHeap::Discardable) : 0u) : 0u;
            GlobalHeap::Block *made = heap.Allocate(size, flags, uint16_t(1 + below(3)), below(30) == 0);
            if (!made)
                break;
            CHECK(made->size >= size && !held.contains(made->Handle()));
            fill(*made, held[made->Handle()]);
            break;
        }
        case 2:
            heap.Free(*block);
            CHECK(!heap.Find(chosen->first));
            held.erase(chosen);
            break;
        case 3:
        {
            const bool was_empty = !block->size;
            const uint32_t old_size = block->size, size = 1 + below(below(4) ? 8000 : 200000);
            if (!heap.Resize(*block, size, true, block->moveable))
                break;
            CHECK(block->size >= size);
            const uint8_t *data = heap.Data(*block);
            if (!was_empty)
                CHECK(chosen->second.pattern.IsAt(data, std::min(old_size, block->size)));
            CHECK(std::all_of(data + std::min(old_size, block->size), data + block->size, [](uint8_t c) { return !c; }));
            // It may have another handle now.
            Held one;
            fill(*block, one);
            held.erase(chosen);
            held[block->Handle()] = one;
            break;
        }
        case 4:
            if (block->size && block->locks < 3)
                ++block->locks;
            chosen->second.still = !block->moveable || block->locks;
            chosen->second.address = block->address;
            break;
        case 5:
            if (block->locks)
                --block->locks;
            heap.Touch(*block);
            chosen->second.still = !block->moveable || block->locks;
            break;
        case 6:
            if (below(2))
                EQUAL(heap.Discard(*block), !block->size || (block->discardable && !block->locks));
            else
                heap.Compact(below(3) ? 0 : 1000000, false);
            break;
        }
        CheckGlobalHeap(heap, guest, held);
        if (step % (steps / 4) == steps / 4 - 1) // everything of one owner goes at once
        {
            heap.FreeOwned(2);
            for (auto next = held.begin(); next != held.end();)
                next = heap.Find(next->first) ? std::next(next) : held.erase(next);
        }
    }
}
void GlobalHeapRandom() { UseGlobalHeap(false); }
void GlobalHeapMoving() { UseGlobalHeap(true); }

// Full memory: the discardable block that was used longest ago goes first, and
// never a locked one.
void GlobalHeapFull()
{
    Guest guest;
    Create(guest);
    GlobalHeap heap(guest);
    constexpr uint32_t Size = 1 << 20;
    std::vector<uint16_t> handles;
    while (heap.LargestFree() >= Size)
        handles.push_back(heap.Allocate(Size, GlobalHeap::Moveable | GlobalHeap::Discardable, 1)->Handle());
    CHECK(handles.size() > 40);
    heap.Find(handles[0])->locks = 1;
    heap.Touch(*heap.Find(handles[1]));
    for (unsigned oldest : {2u, 3u, 4u})
    {
        CHECK(heap.Allocate(Size, GlobalHeap::Moveable, 1));
        for (unsigned i = 0; i < handles.size(); ++i)
            EQUAL(heap.Find(handles[i])->size, i >= 2 && i <= oldest ? 0 : Size);
    }
    // Moveable blocks fill the rest; then there is no more.
    while (heap.Allocate(Size, GlobalHeap::Moveable, 1)) {}
    EQUAL(heap.Find(handles[0])->size, Size);
    EQUAL(heap.Find(handles[1])->size, 0);
    CHECK(!heap.Allocate(GuestMemory::Size, GlobalHeap::Moveable, 1));
}

// --- the local heap

uint16_t WordAt(const uint8_t *at) { return uint16_t(at[0] | at[1] << 8); }

// The lists in the segment, as GDI may walk them
void CheckLocalHeap(const uint8_t *data, uint32_t size)
{
    const unsigned info = WordAt(data + 6), first = WordAt(data + info + 6), last = WordAt(data + info + 10);
    CHECK(last < size);
    unsigned blocks = 1, free_blocks = 0;
    for (unsigned block = first; block != last; ++blocks)
    {
        const unsigned next = WordAt(data + block + 2);
        CHECK(next > block && next <= last && !(next & 3));
        EQUAL(WordAt(data + next) & ~3u, block);
        if (!(WordAt(data + block) & 1))
        {
            ++free_blocks;
            EQUAL(WordAt(data + block + 4), next - block);
            CHECK(WordAt(data + next) & 1); // two free ones are joined
        }
        block = next;
    }
    EQUAL(blocks, WordAt(data + info + 4));
    unsigned before = first;
    for (unsigned block = WordAt(data + first + 8); block != last; block = WordAt(data + block + 8))
    {
        CHECK(block > before && free_blocks--);
        EQUAL(WordAt(data + block + 6), before);
        before = block;
    }
    EQUAL(free_blocks, 0u);
}

// KERNEL's words at the start of the segment, but the heap's address in word 6
bool KernelsWordsAre(uint8_t value, const uint8_t *data)
{
    return std::all_of(data, data + 6, [&](uint8_t byte) { return byte == value; }) &&
           std::all_of(data + 8, data + 12, [&](uint8_t byte) { return byte == value; });
}

void UseLocalHeap(uint16_t start)
{
    Folder folder;
    Kernel kernel(folder.path);
    Create(kernel.guest);
    const uint16_t selector = kernel.heap.Allocate(0x1000, GlobalHeap::Moveable, 1)->selector;
    std::fill_n(kernel.guest.At(FarPointer(selector, 0), 12), 12, uint8_t(0x5a));
    CHECK(LocalHeap(kernel, selector).Init(start, 0xfff));
    std::mt19937 random(3);
    const auto below = [&](uint32_t n) { return uint32_t(random() % n); };
    struct Held
    {
        Pattern pattern;
        uint16_t locked_at = 0;
    };
    std::map<uint16_t, Held> held;
    unsigned refused = 0;
    for (unsigned step = 0; step < 30000; ++step)
    {
        LocalHeap heap(kernel, selector);
        const auto data = [&](uint16_t handle) {
            const uint16_t at = handle & 2 ? WordAt(kernel.guest.At(FarPointer(selector, handle), 2)) : handle;
            return kernel.guest.At(FarPointer(selector, at), std::max<unsigned>(heap.Size(handle), 1));
        };
        const auto fill = [&](uint16_t handle, Held &one) {
            one.pattern.seed = uint32_t(random());
            one.pattern.Write(data(handle), heap.Size(handle));
        };
        auto chosen = held.begin();
        if (!held.empty())
            std::advance(chosen, below(uint32_t(held.size())));
        switch (held.size() < 5 ? 0 : below(6))
        {
        case 0:
        case 1:
        {
            const auto size = uint16_t(1 + below(below(5) ? 100 : 3000));
            const uint16_t handle = heap.Alloc(below(2) ? LocalHeap::Moveable : 0u, size);
            refused += !handle;
            if (!handle)
                break;
            CHECK(heap.Size(handle) >= size && !held.contains(handle));
            fill(handle, held[handle]);
            break;
        }
        case 2:
        case 3:
            if (chosen->second.locked_at)
                heap.Unlock(chosen->first);
            heap.Free(chosen->first);
            held.erase(chosen);
            break;
        case 4:
        {
            if (chosen->second.locked_at)
                break;
            const auto size = uint16_t(1 + below(300));
            const uint16_t handle = heap.ReAlloc(chosen->first, size, LocalHeap::Moveable);
            if (!handle)
                break;
            Held one = chosen->second;
            CHECK(heap.Size(handle) >= size && one.pattern.IsAt(data(handle), heap.Size(handle)));
            fill(handle, one);
            held.erase(chosen);
            held[handle] = one;
            break;
        }
        case 5:
            if (!(chosen->first & 2))
                heap.Compact(uint16_t(below(2000)));
            else if (chosen->second.locked_at)
            {
                EQUAL(heap.Unlock(chosen->first), 0);
                chosen->second.locked_at = 0;
            }
            else
                chosen->second.locked_at = heap.Lock(chosen->first);
            break;
        }
        const uint8_t *const segment = kernel.guest.At(FarPointer(selector, 0), 12);
        CheckLocalHeap(segment, kernel.heap.Find(selector)->size);
        CHECK(KernelsWordsAre(0x5a, segment));
        for (const auto &[handle, one] : held)
        {
            CHECK(one.pattern.IsAt(data(handle), heap.Size(handle)));
            if (one.locked_at)
                EQUAL(WordAt(kernel.guest.At(FarPointer(selector, handle), 2)), one.locked_at);
        }
    }
    CHECK(refused > 0); // 64 KB were full at times
}

void LocalHeapRandom() { UseLocalHeap(0x100); }
void LocalHeapFromTheStart() { UseLocalHeap(0); } // the whole segment, as MMSYSTEM asks for it

// Programs write past the end of their blocks. Whatever that does to the heap's
// own words, its functions come to an end and stay inside the segment.
void LocalHeapDamaged()
{
    Folder folder;
    Kernel kernel(folder.path);
    Create(kernel.guest);
    constexpr uint32_t Size = 0x1000;
    const uint16_t below = kernel.heap.Allocate(Size, 0, 1)->selector;
    const uint16_t selector = kernel.heap.Allocate(Size, 0, 1)->selector;
    const uint16_t above = kernel.heap.Allocate(Size, 0, 1)->selector;
    for (const uint16_t neighbour : {below, above})
        std::fill_n(kernel.guest.At(FarPointer(neighbour, 0), Size), Size, uint8_t(0x5a));
    CHECK(LocalHeap(kernel, selector).Init(0x100, Size - 1));
    std::array<uint16_t, 40> handles;
    for (unsigned i = 0; i < handles.size(); ++i)
        handles[i] = LocalHeap(kernel, selector).Alloc(i % 3 ? unsigned(LocalHeap::Moveable) : 0u, uint16_t(20 + i));
    for (unsigned i = 0; i < handles.size(); i += 4)
        LocalHeap(kernel, selector).Free(handles[i]);
    uint8_t *data = kernel.guest.At(FarPointer(selector, 0), Size);
    std::fill_n(data, 6, uint8_t(0x5a));
    std::fill_n(data + 8, 4, uint8_t(0x5a));
    const std::vector<uint8_t> whole(data, data + Size);
    const unsigned info = WordAt(data + 6), first = WordAt(data + info + 6), notify = info + 0x1e;
    const auto start_again = [&] { // it may have grown, and moved for that
        CHECK(kernel.heap.Resize(*kernel.heap.Find(selector), Size, false));
        data = kernel.guest.At(FarPointer(selector, 0), Size);
        std::copy(whole.begin(), whole.end(), data);
    };
    std::mt19937 random(5);
    const auto any = [&](uint32_t n) { return uint32_t(random() % n); };
    for (unsigned round = 0; round < 50000; ++round)
    {
        start_again();
        for (unsigned words = 1 + any(4); words; --words)
        {
            // Places in the heap, its description, KERNEL's words in front of it, and any others
            const unsigned at = any(8) ? first + any((Size - first) / 2) * 2 : info + (any(2) ? 6 : 10); // the first and last block
            const unsigned aims[] = {any(Size / 4) * 4, any(Size / 4) * 4, notify - 8 + any(6) * 2, any(16), any(0x10000)};
            const unsigned value = aims[any(std::size(aims))];
            if (at == notify || at == notify + 2)
                continue; // the program's function, which KERNEL calls
            data[at] = uint8_t(value);
            data[at + 1] = uint8_t(value >> 8);
        }
        LocalHeap heap(kernel, selector);
        for (unsigned step = 0; step < 6; ++step)
        {
            const uint16_t handle = handles[any(handles.size())];
            switch (any(6))
            {
            case 0: heap.Alloc(any(2) ? LocalHeap::Moveable | LocalHeap::ZeroInit : LocalHeap::ZeroInit, uint16_t(1 + any(300))); break;
            case 1: heap.Free(handle); break;
            case 2: heap.ReAlloc(handle, uint16_t(1 + any(300)), LocalHeap::Moveable | LocalHeap::ZeroInit); break;
            case 3: heap.Compact(uint16_t(any(Size))); break;
            case 4: heap.CountFree(); break;
            case 5: heap.Shrink(uint16_t(any(Size))); break;
            }
        }
        const uint8_t *const now = kernel.guest.At(FarPointer(selector, 0), notify + 4);
        CHECK(KernelsWordsAre(0x5a, now));
        CHECK(std::equal(now + notify, now + notify + 4, &whole[notify]));
    }
    CHECK(kernel.damaged.contains({selector, "local heap"})); // it was told

    // The heap seems to end far outside the segment, and its last free block too.
    start_again();
    const unsigned last_free = WordAt(data + WordAt(data + info + 10) + 6);
    Store16(data + info + 10, 0x9000);
    Store16(data + last_free + 2, 0x9000);
    EQUAL(LocalHeap(kernel, selector).Alloc(LocalHeap::Moveable | LocalHeap::ZeroInit, 100), 0);
    for (const uint16_t neighbour : {below, above})
        EQUAL(std::count(kernel.guest.At(FarPointer(neighbour, 0), Size), kernel.guest.At(FarPointer(neighbour, 0), Size) + Size, 0x5a), Size);
}

// --- files

std::string Full(const char *name, const char *directory = "WINDOWS\\SYSTEM")
{
    Place place;
    place.directory = directory;
    std::string full;
    const DosError error = Files::FullPath(place, name, full);
    return error ? "error " + std::to_string(error) : full;
}

void FileNames()
{
    EQUAL(Full("a.txt"), "C:\\WINDOWS\\SYSTEM\\A.TXT");
    EQUAL(Full("..\\win.ini"), "C:\\WINDOWS\\WIN.INI");
    EQUAL(Full("\\x"), "C:\\X");
    EQUAL(Full("c:x"), "C:\\WINDOWS\\SYSTEM\\X");
    EQUAL(Full("c:/a/b/./c"), "C:\\A\\B\\C");
    EQUAL(Full("C:\\"), "C:\\");
    EQUAL(Full("verylongname.extension"), "C:\\WINDOWS\\SYSTEM\\VERYLONG.EXT");
    EQUAL(Full("*.*"), "C:\\WINDOWS\\SYSTEM\\*.*");
    EQUAL(Full("a:x"), "A:\\X");
    // Nothing leads out of the drive.
    for (const char *name : {"..\\..\\..\\etc", "\\..\\etc", "c:\\windows\\..\\..\\etc", "...", "..\\...\\...\\...\\etc"})
        EQUAL(Full(name).substr(0, 5), "error");
}

void WriteFile(const fs::path &path, const std::string &text) { std::ofstream(path, std::ios::binary) << text; }

void FilesOfTheHost()
{
    Folder folder;
    const Files files(folder.path);
    fs::create_directories(folder.path / "Sub/deeper");
    WriteFile(folder.path / "Sub/Mixed.Txt", "12345");
    WriteFile(folder.path / "Sub/a long name.text", "");
    WriteFile(folder.path / "Sub/.hidden", "");
    fs::path host;
    EQUAL(files.Locate("C:\\SUB\\MIXED.TXT", host), NoError);
    EQUAL(host.string(), (folder.path / "Sub/Mixed.Txt").string());
    EQUAL(files.Locate("C:\\SUB\\NEW.TXT", host), FileNotFound);
    EQUAL(host.string(), (folder.path / "Sub/NEW.TXT").string());
    EQUAL(files.Locate("C:\\NONE\\NEW.TXT", host), PathNotFound);
    EQUAL(files.Locate("C:\\SUB\\MIXED.TXT\\X", host), PathNotFound);
    EQUAL(files.Locate("D:\\X", host), PathNotFound);

    std::vector<FileInfo> found;
    EQUAL(files.List("C:\\SUB\\*.*", 0, found), NoError);
    EQUAL(found.size(), 1u); // names that DOS cannot have are not shown
    EQUAL(found[0].name, "MIXED.TXT");
    EQUAL(found[0].size, 5u);
    found.clear();
    EQUAL(files.List("C:\\SUB\\*.*", Directory, found), NoError);
    EQUAL(found.size(), 4u);
    EQUAL(found[0].name, ".");
    EQUAL(found[2].name, "DEEPER");
    found.clear();
    EQUAL(files.List("C:\\SUB\\M????.T*", 0, found), NoError);
    EQUAL(files.List("C:\\SUB\\M???.T*", 0, found), NoError);
    EQUAL(found.size(), 1u);
    found.clear();
    EQUAL(files.List("C:\\SUB\\?.*", 0, found), NoMoreFiles);

    EQUAL(files.SetAttributes("C:\\SUB\\MIXED.TXT", ReadOnly | Archive), NoError);
    unsigned attributes = 0;
    EQUAL(files.Attributes("C:\\SUB\\MIXED.TXT", attributes), NoError);
    EQUAL(attributes, unsigned(ReadOnly | Archive));
    EQUAL(files.Remove("C:\\SUB\\MIXED.TXT"), AccessDenied);
    EQUAL(files.SetAttributes("C:\\SUB\\MIXED.TXT", Archive), NoError);
    EQUAL(files.Remove("C:\\SUB\\MIXED.TXT"), NoError);
    CHECK(!fs::exists(folder.path / "Sub/Mixed.Txt"));
    EQUAL(files.RemoveDirectory("C:\\"), AccessDenied);
}

std::string ReadFile(const fs::path &path)
{
    std::ifstream stream(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), {});
}

// While the disk is busy, writing waits (pwrite, at the end of this file).
struct
{
    std::mutex mutex;
    std::condition_variable changed;
    bool busy = false;
    unsigned writes = 0;

    void SetBusy(bool now)
    {
        const std::lock_guard lock(mutex);
        busy = now;
        changed.notify_all();
    }
    void Wait()
    {
        std::unique_lock lock(mutex);
        changed.wait(lock, [this] { return !busy; });
        ++writes;
    }
} disk;

void WritingLater()
{
    Folder folder;
    const Files files(folder.path);
    const fs::path host = folder.path / "A.INI";
    WriteFile(host, "the old and longer text");
    disk.SetBusy(true);
    for (const char *text : {"first", "second", "the last"}) // nobody waits
        EQUAL(files.WriteLater("C:\\A.INI", text), NoError);
    CHECK(files.Exists("C:\\A.INI"));
    EQUAL(ReadFile(host), "the old and longer text");

    // Whoever uses the file does wait.
    std::thread later([] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        disk.SetBusy(false);
    });
    std::vector<FileInfo> found;
    EQUAL(files.List("C:\\*.INI", 0, found), NoError);
    EQUAL(found[0].size, 8u);
    EQUAL(ReadFile(host), "the last");
    CHECK(disk.writes <= 2); // what came while the first one waited is one write
    later.join();

    EQUAL(files.WriteLater("C:\\NEW.INI", "new"), NoError);
    EQUAL(files.WriteLater("C:\\NONE\\NEW.INI", "new"), PathNotFound);
    files.EndWriting();
    EQUAL(ReadFile(folder.path / "NEW.INI"), "new");
    EQUAL(files.WriteLater("C:\\NEW.INI", "too late"), NoError);
    EQUAL(ReadFile(folder.path / "NEW.INI"), "new");
}

// Drives C: and E:, folders of the host, and A:, whose disk changes.
void DrivesOfDos()
{
    Folder folder, other, floppy, second;
    Kernel kernel(folder.path);
    std::string error;
    CHECK(kernel.guest.Create(error));
    Dos &dos = kernel.dos;
    dos.AddProcess(1, nullptr);
    dos.Select(1);
    dos.files.AddDrive(4, Files::Kind::HardDisk);
    dos.files.Insert(4, std::make_shared<HostFolder>(other.path, "OTHER"));
    dos.files.AddDrive(0, Files::Kind::Floppy);
    const auto full = [&](const char *name) {
        DosError failed = NoError;
        const std::string path = dos.FullPathOf(name, failed);
        return failed ? "error " + std::to_string(failed) : path;
    };
    const auto call = [&](uint16_t ax, uint16_t dx) {
        Registers r = {};
        r.eax = ax;
        r.edx = dx;
        dos.Interrupt(r);
        return r;
    };
    fs::create_directories(folder.path / "ONE");
    fs::create_directories(other.path / "TWO");
    fs::create_directories(floppy.path / "DISK1");
    WriteFile(floppy.path / "DISK1/A.TXT", "first");
    fs::create_directories(second.path / "DISK2");

    // Each drive has its own current directory.
    dos.current->place.directory = "ONE";
    call(0x0e00, 4);
    EQUAL(dos.current->place.drive, 4u);
    EQUAL(full("x"), "E:\\X");
    dos.current->place.directory = "TWO";
    EQUAL(full("c:x"), "C:\\ONE\\X");
    call(0x0e00, 2);
    EQUAL(full("x"), "C:\\ONE\\X");
    EQUAL(full("e:x"), "E:\\TWO\\X");
    call(0x0e00, 7); // there is no H:
    EQUAL(dos.current->place.drive, 2u);

    // Files on a folder of the host are written; from drive to drive nothing is renamed.
    uint16_t handle = 0;
    EQUAL(dos.CreatePath("E:\\TWO\\NEW.TXT", 0, false, handle), NoError);
    EQUAL(dos.Close(handle), NoError);
    CHECK(fs::exists(other.path / "TWO/NEW.TXT"));
    EQUAL(dos.files.Rename("E:\\TWO\\NEW.TXT", "C:\\NEW.TXT"), NotSameDrive);

    // An empty drive: the user is asked until there is a disk, or says no.
    std::vector<std::string> asked;
    dos.on_disk_error = [&](unsigned drive, DosError why) {
        asked.push_back(std::to_string(drive) + " " + std::to_string(why));
        return asked.size() < 3;
    };
    const auto look = [&] { return dos.files.Exists("A:\\DISK1\\A.TXT") ? NoError : NotReady; };
    EQUAL(dos.WithDisk(look), NotReady);
    EQUAL(asked.size(), 3u);
    EQUAL(asked[0], "0 21");
    dos.on_disk_error = [&](unsigned drive, DosError) {
        dos.files.Insert(drive, std::make_shared<HostFolder>(floppy.path, "FIRST", true));
        return true;
    };
    EQUAL(dos.WithDisk(look), NoError);
    EQUAL(dos.AfterFailure(0x3d, NotReady), PathNotFound);
    EQUAL(dos.AfterFailure(0x47, NotReady), BadDrive);
    EQUAL(dos.AfterFailure(0x3c, WriteProtected), AccessDenied);

    // The next disk does not have the current directory: it is the root then.
    call(0x0e00, 0);
    dos.current->place.directory = "DISK1";
    EQUAL(full("a.txt"), "A:\\DISK1\\A.TXT");
    EQUAL(dos.OpenPath("A:\\DISK1\\A.TXT", 0, handle), NoError);
    CHECK(dos.files.TakeChange(0));
    CHECK(!dos.files.TakeChange(0));
    dos.files.Insert(0, std::make_shared<HostFolder>(second.path, "SECOND", true));
    CHECK(dos.files.TakeChange(0));
    EQUAL(full("a.txt"), "A:\\A.TXT");
    uint32_t place = 0;
    EQUAL(dos.Seek(handle, 0, 2, place), NoError); // a file that is open stays so
    EQUAL(place, 5u);

    // Nothing is ever written to a disk like this, though the host would allow it.
    dos.on_disk_error = [](unsigned, DosError) { return false; };
    EQUAL(dos.files.MakeDirectory("A:\\X"), WriteProtected);
    EQUAL(dos.files.RemoveDirectory("A:\\DISK2"), WriteProtected);
    EQUAL(dos.files.Remove("A:\\DISK2"), WriteProtected);
    EQUAL(dos.files.WriteLater("A:\\X.INI", "text"), WriteProtected);
    EQUAL(dos.files.SetAttributes("A:\\DISK2", 0), WriteProtected);
    EQUAL(dos.files.Rename("A:\\DISK2", "A:\\X"), WriteProtected);
    EQUAL(dos.CreatePath("A:\\X.TXT", 0, false, handle), WriteProtected);
    // The last error in full: its class, what to do, and where it was
    dos.files.Insert(0, nullptr);
    EQUAL(call(0x3600, 1).eax & 0xffff, 0xffffu);
    const Registers error_now = call(0x5900, 0);
    EQUAL(error_now.eax & 0xffff, 21u);
    EQUAL(error_now.ebx & 0xffff, 0x0507u);
    EQUAL(error_now.ecx >> 8 & 0xff, 2u);
    EQUAL(std::distance(fs::directory_iterator(second.path), fs::directory_iterator()), 1);
}

// A file that somebody has for himself: another open gets an error, and the user is never asked. Without the driver of
// Enhanced mode everybody may have it.
void FilesOpenTwice()
{
    Folder folder;
    Kernel kernel(folder.path);
    std::string error;
    CHECK(kernel.guest.Create(error));
    Dos &dos = kernel.dos;
    dos.AddProcess(1, nullptr);
    dos.Select(1);
    WriteFile(folder.path / "A.TXT", "text");
    unsigned asked = 0;
    dos.on_disk_error = [&](unsigned, DosError) {
        ++asked;
        return false;
    };
    uint16_t handle = 0, other = 0;
    const auto open_again = [&] { return dos.OpenPath("C:\\A.TXT", 0, other); };
    EQUAL(dos.OpenPath("C:\\A.TXT", 0x12, handle), NoError);
    EQUAL(dos.WithDisk(open_again), NoError);
    EQUAL(dos.Close(other), NoError);
    dos.has_share = true;
    EQUAL(dos.WithDisk(open_again), SharingViolation);
    EQUAL(asked, 0u);
}

// An image of 1.44 MB without files, as programs without a first sector of DOS left it
std::vector<uint8_t> EmptyFloppy()
{
    std::vector<uint8_t> image(size_t(2880) * 512);
    for (const size_t table : {512, 10 * 512})
    {
        image[table] = 0xf0;
        image[table + 1] = image[table + 2] = 0xff;
    }
    return image;
}

std::string ContentsOf(Disk &disk, const std::string &path)
{
    std::shared_ptr<DiskFile> file;
    if (disk.Open(path, Disk::Access::Read, file))
        return "none";
    std::string text(20000, 0);
    text.resize(size_t(std::max<ssize_t>(file->Read(reinterpret_cast<uint8_t *>(text.data()), text.size()), 0)));
    return text;
}

void ImagesOfFloppies()
{
    Folder folder;
    const fs::path path = folder.path / "a.img";
    const auto fill = [&](const std::vector<uint8_t> &bytes) { WriteFile(path, std::string(bytes.begin(), bytes.end())); };
    fill(EmptyFloppy());
    std::string error;
    std::shared_ptr<FloppyImage> disk = FloppyImage::Read(path, error);
    CHECK(disk);
    CHECK(!disk->IsProtected());
    const std::string text(3000, 'x');
    EQUAL(disk->WriteLater("ONE.TXT", text), NoError);
    EQUAL(disk->FreeBytes(), (2847u - 6) * 512);

    // The host has it at once, and the same file is the same disk.
    EQUAL(fs::file_size(path), 2880u * 512);
    CHECK(FloppyImage::Read(path, error) == disk);
    // A file that is open when it is deleted is not the next one in its place.
    std::shared_ptr<DiskFile> old, next;
    uint8_t byte = 0;
    EQUAL(disk->Open("ONE.TXT", Disk::Access::Both, old), NoError);
    EQUAL(disk->Remove("ONE.TXT"), NoError);
    EQUAL(disk->Create("TWO.TXT", 0, false, next), NoError);
    EQUAL(next->Write(reinterpret_cast<const uint8_t *>("two"), 3), 3);
    EQUAL(old->Read(&byte, 1), -1);
    EQUAL(old->Write(&byte, 1), -1);
    CHECK(!old->EndHere());
    EQUAL(ContentsOf(*disk, "TWO.TXT"), "two");
    // What is behind the end of a file reads as zeros once the file is longer.
    EQUAL(next->Seek(1, SEEK_SET), 1);
    CHECK(next->EndHere());
    EQUAL(next->Seek(4, SEEK_SET), 4);
    EQUAL(next->Write(reinterpret_cast<const uint8_t *>("o"), 1), 1);
    EQUAL(ContentsOf(*disk, "TWO.TXT"), std::string("t\0\0\0o", 5));
    EQUAL(next->Seek(-1, SEEK_SET), -1);

    // Somebody else writes to the file: whoever puts it into the drive again has the new one.
    fs::last_write_time(path, fs::last_write_time(path) + std::chrono::seconds(2));
    const std::shared_ptr<FloppyImage> again = FloppyImage::Read(path, error);
    CHECK(again && again != disk);
    EQUAL(ContentsOf(*again, "TWO.TXT").size(), 5u);

    // The end of the image is missing: it reads as zeros, and comes back once a program writes there.
    std::vector<uint8_t> cut = EmptyFloppy();
    cut.resize(size_t(360) * 1024);
    cut[11] = 0, cut[12] = 2, cut[13] = 1, cut[14] = 1, cut[16] = 2, cut[17] = 224, cut[19] = 0x40, cut[20] = 0x0b;
    cut[21] = 0xf0, cut[22] = 9, cut[24] = 18, cut[26] = 2;
    fill(cut);
    const std::shared_ptr<FloppyImage> part = FloppyImage::Read(path, error);
    CHECK(part);
    std::vector<uint8_t> sector(512, 1);
    CHECK(part->ReadSectors(2879, 1, sector.data()));
    EQUAL(sector[511], 0);
    EQUAL(part->WriteLater("BIG.BIN", std::string(700000, 'x')), NoError);
    EQUAL(part->WriteLater("TOO.BIG", std::string(800000, 'x')), AccessDenied);
    EQUAL(part->WriteLater("SMALL.BIN", "small"), NoError);
    EQUAL(ContentsOf(*part, "SMALL.BIN"), "small");
    CHECK(fs::file_size(path) > 700000);

    // Read-only for Linux: the tab is closed.
    fill(EmptyFloppy());
    fs::permissions(path, fs::perms::owner_read);
    const std::shared_ptr<FloppyImage> locked = FloppyImage::Read(path, error);
    CHECK(locked && locked->IsProtected());
    EQUAL(locked->WriteLater("ONE.TXT", text), WriteProtected);
    EQUAL(locked->MakeDirectory("SUB"), WriteProtected);
    EQUAL(locked->Relabel("LABEL"), WriteProtected);
    CHECK(!locked->WriteSectors(0, 1, cut.data()));
}

void Times()
{
    for (const std::time_t seconds : {std::time_t(946684800), std::time_t(1767000000)})
        EQUAL(DosTime::From(seconds).Seconds(), seconds);
    EQUAL(DosTime::From(0).date, 0x21); // before DOS's first day
}

// The host's clock goes on by this without a tick (gettimeofday, at the end of this file).
long host_ahead = 0;

unsigned SecondsOf(Kernel &kernel)
{
    Registers r = {};
    r.eax = 0x2c00;
    CHECK(kernel.dos.Interrupt(r));
    return (r.ecx >> 8 & 0xff) * 3600 + (r.ecx & 0xff) * 60 + (r.edx >> 8 & 0xff);
}

// As on DOS, the time is what the BIOS's ticks say once a program sets them, also
// when the host was too busy for the ticks and its clock is far ahead of them.
void TimeFromTicks()
{
    Folder folder;
    Kernel kernel(folder.path);
    Create(kernel.guest);
    kernel.dos.current = &kernel.dos.AddProcess(1, nullptr);
    const auto set = [&](unsigned seconds) {
        Store32(kernel.guest.memory.At(Dos::BiosTicks), uint32_t((seconds + 0.2) * Dos::TicksOfDay / 86400));
    };
    kernel.dos.SetTicks();
    for (const unsigned time : {0u, 36665u, 86390u})
        for (const long busy : {0L, 3L, 3000L})
        {
            set(time);
            EQUAL(SecondsOf(kernel), time);
            host_ahead += busy;
            EQUAL(SecondsOf(kernel) / 10, (time + unsigned(busy)) % 86400 / 10); // it goes on by itself
            set(time + 1);
            EQUAL(SecondsOf(kernel), time + 1);
        }
    host_ahead = 0;
}

const Test tests[] = {
    {"global_heap_random", GlobalHeapRandom},
    {"global_heap_moving", GlobalHeapMoving},
    {"global_heap_full", GlobalHeapFull},
    {"local_heap_random", LocalHeapRandom},
    {"local_heap_from_the_start", LocalHeapFromTheStart},
    {"local_heap_damaged", LocalHeapDamaged},
    {"file_names", FileNames},
    {"files_of_the_host", FilesOfTheHost},
    {"drives", DrivesOfDos},
    {"images of floppies", ImagesOfFloppies},
    {"files open twice", FilesOpenTwice},
    {"writing_later", WritingLater},
    {"times", Times},
    {"time_from_ticks", TimeFromTicks},
};

} // namespace

// In place of the C library's
ssize_t pwrite(int descriptor, const void *data, size_t size, off_t at)
{
    disk.Wait();
    return lseek(descriptor, at, SEEK_SET) < 0 ? -1 : write(descriptor, data, size);
}

int gettimeofday(timeval *now, void *) noexcept
{
    timespec real;
    clock_gettime(CLOCK_REALTIME, &real);
    *now = {real.tv_sec + host_ahead, real.tv_nsec / 1000};
    return 0;
}

int main(int argc, char **argv) { return RunTests(tests, argc > 1 ? argv[1] : nullptr); }
