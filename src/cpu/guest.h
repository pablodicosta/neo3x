// SPDX-License-Identifier: GPL-2.0-or-later
// The guest as a whole: its memory, segments and processor, and the calls
// between 16-bit code and C++ in both directions.
#pragma once
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

#include "cpu/ldt.h"
#include "cpu/memory.h"
#include "cpu/native_cpu.h"

namespace neo3x
{

class Guest;

// One call of a 16-bit program to a C++ function, by Windows' Pascal
// convention: arguments pushed from left to right, removed by the callee,
// result in AX or DX:AX.
class Call
{
  public:
    Call(Guest &owner, const uint8_t *last_argument) : guest(owner), arguments(last_argument) {}
    Guest &guest;

    // An argument by its distance in bytes from the last one: of
    // F(WORD a, LONG b, WORD c), c is at 0, b at 2 and a at 6.
    uint16_t Word(unsigned distance) const;
    uint32_t Long(unsigned distance) const;
    void Return(uint16_t value);
    void ReturnLong(uint32_t value);

  private:
    const uint8_t *arguments;
};

struct Function
{
    const char *name;
    uint16_t argument_bytes;
    void (*serve)(Call &);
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

    // The number for the stub of a function.
    uint16_t AddFunction(const Function &function);
    static void WriteStub(uint8_t *at, uint16_t number);

    // What the guest does besides calling stubs. Each returns true when it
    // served the event and the guest can go on.
    std::function<bool(Guest &, unsigned number)> on_interrupt;
    std::function<bool(Guest &, uint16_t selector)> on_not_present;
    std::function<bool(Guest &)> on_break;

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
    std::vector<Function> functions{{"return", 0, nullptr}};
    uint16_t return_selector = 0;
};

} // namespace neo3x
