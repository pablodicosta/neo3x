// SPDX-License-Identifier: GPL-2.0-or-later
// The guest as a whole: its memory, segments and processor, and the calls
// between 16-bit code and C++ in both directions.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <initializer_list>
#include <string>
#include <string_view>
#include "cpu/ldt.h"
#include "cpu/memory.h"
#include "cpu/native_cpu.h"

namespace neo3x
{

class Guest;

// One call of a 16-bit program to a C++ function, by Windows' Pascal
// convention: arguments pushed from left to right, removed by the callee,
// result in AX or DX:AX. The arguments are a copy, and guest.cpu.registers
// are already those behind the call: the function may move the caller's
// stack in memory, or send the caller somewhere else.
class Call
{
  public:
    static constexpr unsigned MostArgumentBytes = 32;

    explicit Call(Guest &owner) : guest(owner) {}
    Guest &guest;

    // An argument by its distance in bytes from the last one: of
    // F(WORD a, LONG b, WORD c), c is at 0, b at 2 and a at 6.
    uint16_t Word(unsigned distance) const;
    uint32_t Long(unsigned distance) const;
    void Return(uint16_t value);
    void ReturnLong(uint32_t value);

  private:
    friend class Guest;
    std::array<uint8_t, MostArgumentBytes> arguments = {};
};

struct Function
{
    const char *name;
    uint16_t argument_bytes;
    std::function<void(Call &)> serve;
};

class Guest
{
  public:
    // A stub is what 16-bit code calls to reach a C++ function: INT E0h and
    // the number of the function. The host does the far return itself.
    static constexpr unsigned StubSize = 4;
    static constexpr unsigned StubInterrupt = 0xe0;

    GuestMemory memory;
    Ldt ldt;
    Cpu cpu{ldt};

    bool Create(std::string &error);

    // Host address of `size` bytes at a far pointer (selector in the high
    // word), or null: Ldt::Pointer.
    uint8_t *At(uint32_t pointer, uint32_t size) const { return ldt.Pointer(pointer >> 16, pointer & 0xffff, size); }
    // The characters up to a zero. False when there is none before the
    // segment's end or within `most` characters.
    bool ReadString(uint32_t pointer, std::string &text, size_t most = 0xffff) const;
    // As much of the text as `room` bytes hold with a zero behind it. Returns
    // the number of characters written.
    uint16_t WriteString(uint32_t pointer, std::string_view text, uint32_t room) const;

    // The number for the stub of a function.
    uint16_t AddFunction(const Function &function);
    static void WriteStub(uint8_t *at, uint16_t number);

    // What the guest does besides calling stubs. Each returns true when it
    // served the event and the guest can go on.
    std::function<bool(Guest &, unsigned number)> on_interrupt;
    std::function<bool(Guest &, uint16_t selector)> on_not_present;
    std::function<bool(Guest &)> on_break;
    std::function<bool(Guest &, const Event &)> on_exception;

    // Runs from cpu.registers until an event that nobody serves.
    Event Run();

    // Calls the 16-bit far function at entry.cs:entry.eip with these words as
    // its arguments, pushed in this order; `entry` holds all other registers
    // it starts with. Afterwards cpu.registers are what they were, and
    // `result` is DX:AX. False with the event when the function does not
    // return. May be used while serving a call.
    bool CallFar(const Registers &entry, std::initializer_list<uint16_t> arguments, uint32_t &result,
                 Event &failure);

    // One line for a log: what happened, where, and the code there.
    std::string Describe(const Event &event) const;

  private:
    enum class Served
    {
        Yes,
        No,
        Returned // the function of CallFar came back
    };
    Served Serve(Event &event);
    Served ServeStub(Event &event);

    static constexpr uint16_t ReturnNumber = 0; // the stub that CallFar returns to
    std::deque<Function> functions{{"return", 0, nullptr}};
    uint16_t return_selector = 0;
};

} // namespace neo3x
