// SPDX-License-Identifier: GPL-2.0-or-later
#include "kernel/call_log.h"
#include <cstddef>
#include <functional>
#include <string>
#include "cpu/guest.h"
#include "cpu/native_cpu.h"
#include "kernel/exports.h"

namespace neo3x
{

size_t CallLog::Begin(const std::string &module, const Export &function, const Call &call)
{
    Record &record = records[count % Kept];
    record.module = &module;
    record.function = &function;
    record.cs = call.guest.cpu.registers.cs;
    record.ip = call.guest.cpu.registers.ip();
    for (unsigned i = 0; i < function.argument_bytes / 2u; ++i) // as they were pushed
        record.arguments[i] = call.Word(function.argument_bytes - 2 - i * 2);
    record.returned = false;
    return count++;
}

void CallLog::End(size_t number, const Guest &guest)
{
    if (count - number > Kept)
        return;
    Record &record = records[number % Kept];
    record.returned = true;
    record.ax = guest.cpu.registers.ax();
    record.dx = guest.cpu.registers.dx();
}

void CallLog::ForEach(const std::function<void(const Record &)> &use) const
{
    for (size_t number = count < Kept ? 0 : count - Kept; number < count; ++number)
        use(records[number % Kept]);
}

} // namespace neo3x
