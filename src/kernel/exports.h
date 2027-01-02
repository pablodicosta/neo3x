// SPDX-License-Identifier: GPL-2.0-or-later
// The functions a built-in module exports: C++ functions that 16-bit code
// calls by Windows' Pascal convention, which follows from their signature.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>
#include "cpu/guest.h"
#include "cpu/native_cpu.h"

namespace neo3x
{

class Kernel;

struct Export
{
    unsigned ordinal = 0; // 0: not exported, only called through its address
    std::string name;
    uint16_t argument_bytes = 0;
    std::function<void(Kernel &, Call &)> serve; // none: a constant
    uint16_t constant = 0;
};

class Exports
{
  public:
    // R function(Kernel &, arguments...): a uint16_t is a word, a uint32_t a
    // double word or a far pointer (selector in the high word). R is one of
    // them (in AX or DX:AX) or void, which leaves all registers as they are.
    template <typename R, typename... A> void Add(unsigned ordinal, const char *name, R (*function)(Kernel &, A...))
    {
        static_assert(((std::is_same_v<A, uint16_t> || std::is_same_v<A, uint32_t>)&&...));
        constexpr unsigned size = (0u + ... + unsigned(sizeof(A)));
        static_assert(size <= Call::MostArgumentBytes);
        const auto serve = [function](Kernel &kernel, Call &call) {
            [[maybe_unused]] unsigned distance = size;
            // Braces, so that the arguments are taken from left to right.
            const std::tuple<A...> arguments{Take<A>(call, distance)...};
            std::apply([&](A... values) { (LoadSegmentOf(kernel, values), ...); }, arguments);
            const auto invoke = [&](A... values) { return function(kernel, values...); };
            if constexpr (std::is_void_v<R>)
                std::apply(invoke, arguments);
            else if constexpr (std::is_same_v<R, uint32_t>)
                call.ReturnLong(std::apply(invoke, arguments));
            else
                call.Return(std::apply(invoke, arguments));
        };
        all.push_back({ordinal, name, size, serve, 0});
    }
    // The same, and the result is also in CX: AX, or DX of a double word.
    template <typename R, typename... A> void AddAlsoInCx(unsigned ordinal, const char *name, R (*function)(Kernel &, A...))
    {
        Add(ordinal, name, function);
        all.back().serve = [serve = all.back().serve](Kernel &kernel, Call &call) {
            serve(kernel, call);
            Registers &r = call.guest.cpu.registers;
            Registers::Low(r.ecx, uint16_t(sizeof(R) == 4 ? r.edx : r.eax));
        };
    }
    void AddConstant(unsigned ordinal, const char *name, uint16_t value) { all.push_back({ordinal, name, 0, {}, value}); }

    const std::vector<Export> &All() const { return all; }

  private:
    // A function that gets a pointer into a segment which is not in memory
    // loads it, as KRNL386's do when they touch it. A double word that is no
    // pointer does no harm here.
    static void LoadSegmentOf(Kernel &, uint16_t) {}
    static void LoadSegmentOf(Kernel &kernel, uint32_t pointer);
    template <typename T> static T Take(const Call &call, unsigned &distance)
    {
        distance -= sizeof(T);
        if constexpr (sizeof(T) == 4)
            return call.Long(distance);
        else
            return call.Word(distance);
    }
    std::vector<Export> all;
};

// KERNEL's functions, by the file they are in
void AddAtomFunctions(Exports &table);
void AddCatcherFunctions(Exports &table);
void AddFileFunctions(Exports &table);
void AddMemoryFunctions(Exports &table);
void AddModuleFunctions(Exports &table);
void AddOwnLoaderFunctions(Exports &table);
void AddProfileFunctions(Exports &table);
void AddResourceFunctions(Exports &table);
void AddSelectorFunctions(Exports &table);
void AddStringFunctions(Exports &table);
void AddSystemFunctions(Exports &table);
void AddTaskFunctions(Exports &table);
void AddVirtualDevices(Exports &table);

// And those of neo3x's own TOOLHELP.DLL
void AddToolhelp(Exports &table);

} // namespace neo3x
