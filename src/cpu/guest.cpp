// SPDX-License-Identifier: GPL-2.0-or-later
#include "cpu/guest.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <string_view>
#include "cpu/bytes.h"
#include "cpu/ldt.h"
#include "cpu/native_cpu.h"

namespace neo3x
{

namespace
{

// Where the stub that CallFar returns to stands in guest memory.
constexpr uint32_t ReturnStubLinear = 0x600;
constexpr unsigned StackFault = 12;

} // namespace

uint16_t Call::Word(unsigned distance) const { return Load16(arguments.data() + distance); }
uint32_t Call::Long(unsigned distance) const { return Load32(arguments.data() + distance); }
void Call::Return(uint16_t value) { Registers::Low(guest.cpu.registers.eax, value); }
void Call::ReturnLong(uint32_t value)
{
    Return(uint16_t(value));
    Registers::Low(guest.cpu.registers.edx, uint16_t(value >> 16));
}

bool Guest::Create(std::string &error)
{
    if (!memory.Create(error) || !cpu.Initialize(error))
        return false;
    WriteStub(memory.At(ReturnStubLinear), ReturnNumber);
    const unsigned slot = ldt.Allocate();
    Segment stub;
    stub.base = ReturnStubLinear;
    stub.limit = StubSize - 1;
    stub.code = true;
    return_selector = Ldt::Selector(slot);
    return ldt.Set(slot, stub, error);
}

bool Guest::ReadString(uint32_t pointer, std::string &text, size_t most) const
{
    text.clear();
    for (uint32_t offset = 0; offset < most; ++offset)
    {
        const uint8_t *at = ldt.Pointer(uint16_t(pointer >> 16), (pointer & 0xffff) + offset, 1);
        if (!at)
            return false;
        if (!*at)
            return true;
        text += char(*at);
    }
    return false;
}

uint16_t Guest::WriteString(uint32_t pointer, std::string_view text, uint32_t room) const
{
    text = text.substr(0, room ? room - 1 : 0);
    uint8_t *const at = room ? At(pointer, uint32_t(text.size()) + 1) : nullptr;
    if (!at)
        return 0;
    std::copy(text.begin(), text.end(), at);
    at[text.size()] = 0;
    return uint16_t(text.size());
}

uint16_t Guest::AddFunction(const Function &function)
{
    functions.push_back(function);
    return uint16_t(functions.size() - 1);
}

void Guest::WriteStub(uint8_t *at, uint16_t number)
{
    at[0] = 0xcd;
    at[1] = StubInterrupt;
    std::memcpy(at + 2, &number, sizeof number);
}

Guest::Served Guest::ServeStub(Event &event)
{
    Registers &r = cpu.registers;
    const uint8_t *number = ldt.Pointer(r.cs, r.ip(), 2);
    const unsigned index = number ? Load16(number) : unsigned(functions.size());
    if (index == ReturnNumber)
        return Served::Returned;
    if (index >= functions.size())
        return Served::No;
    const Function &function = functions[index];
    const uint8_t *stack = ldt.Pointer(r.ss, r.sp(), 4u + function.argument_bytes);
    if (!stack)
    {
        event = {Event::Exception, StackFault, 0, 0, 0};
        return Served::No;
    }
    Call call(*this);
    std::memcpy(call.arguments.data(), stack + 4, std::min<size_t>(function.argument_bytes, call.arguments.size()));
    // RETF argument_bytes
    r.eip = Load16(stack);
    r.cs = Load16(stack + 2);
    Registers::Low(r.esp, uint16_t(r.sp() + 4 + function.argument_bytes));
    function.serve(call);
    return Served::Yes;
}

Guest::Served Guest::Serve(Event &event)
{
    const auto answer = [](bool served) { return served ? Served::Yes : Served::No; };
    switch (event.kind)
    {
    case Event::Interrupt:
        if (event.number == StubInterrupt)
            return ServeStub(event);
        return answer(on_interrupt && on_interrupt(*this, event.number));
    case Event::NotPresent:
        return answer(on_not_present && on_not_present(*this, event.selector));
    case Event::Break:
        return answer(on_break && on_break(*this));
    case Event::Exception:
        return answer(on_exception && on_exception(*this, event));
    default:
        return Served::No;
    }
}

Event Guest::Run()
{
    for (;;)
    {
        Event event = cpu.Run();
        if (Serve(event) != Served::Yes)
            return event;
    }
}

bool Guest::CallFar(const Registers &entry, std::initializer_list<uint16_t> arguments, uint32_t &result,
                    Event &failure)
{
    const Registers before = cpu.registers;
    Registers &r = cpu.registers;
    r = entry;
    const unsigned size = unsigned(arguments.size()) * 2 + 4;
    uint8_t *stack = ldt.Pointer(r.ss, uint16_t(r.sp() - size), size);
    if (!stack)
    {
        failure = {Event::Exception, StackFault, 0, 0, 0};
        r = before;
        return false;
    }
    const uint16_t back[] = {0, return_selector};
    std::memcpy(stack, back, sizeof back);
    unsigned at = size;
    for (uint16_t word : arguments)
        std::memcpy(stack + (at -= 2), &word, 2);
    Registers::Low(r.esp, uint16_t(r.sp() - size));
    for (;;)
    {
        failure = cpu.Run();
        const Served served = Serve(failure);
        if (served == Served::No)
            return false; // the registers stay as they are, for the report
        if (served == Served::Yes)
            continue;
        // It came back: with its arguments removed, as a Pascal function does,
        // or with all of them left, as the WEP of some libraries written in C.
        const bool balanced =
            r.ss == entry.ss && (r.sp() == entry.sp() || r.sp() == uint16_t(entry.sp() - arguments.size() * 2));
        result = uint32_t(r.dx()) << 16 | r.ax();
        if (balanced)
            r = before;
        return balanced;
    }
}

std::string Guest::Describe(const Event &event) const
{
    const Registers &r = cpu.registers;
    char text[256];
    int used = 0;
    const auto add = [&](const char *format, auto... values) {
        if (used >= 0 && size_t(used) < sizeof text)
            used += std::snprintf(text + used, sizeof text - size_t(used), format, values...);
    };
    switch (event.kind)
    {
    case Event::Interrupt:
        add("INT %02Xh", event.number);
        break;
    case Event::NotPresent:
        add("segment %04X not present", event.selector);
        break;
    case Event::Exception:
        add("exception %u, error code %04X", event.number, event.error);
        if (event.number == 14)
            add(", linear address %08X", event.address);
        if (event.number == 16)
            add(", coprocessor control %04X, status %04X", cpu.fpu.cwd, cpu.fpu.swd);
        break;
    case Event::Break:
        add("%s", "break");
        break;
    case Event::HostError:
        return "host error: " + cpu.Error();
    }
    add(" at %04X:%04X", r.cs, r.ip());
    if (event.kind != Event::Interrupt)
    {
        add("%s", ", code");
        for (unsigned i = 0; i < 8; ++i)
            if (const uint8_t *byte = ldt.Pointer(r.cs, r.eip + i, 1))
                add(" %02X", *byte);
    }
    add("; AX=%04X BX=%04X CX=%04X DX=%04X SI=%04X DI=%04X BP=%04X SP=%04X DS=%04X ES=%04X SS=%04X", r.ax(), r.bx(),
        r.cx(), r.dx(), uint16_t(r.esi), uint16_t(r.edi), uint16_t(r.ebp), r.sp(), r.ds, r.es, r.ss);
    return text;
}

} // namespace neo3x
