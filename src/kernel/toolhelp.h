// SPDX-License-Identifier: GPL-2.0-or-later
// What the parts of neo3x's own TOOLHELP.DLL share.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace neo3x
{

class Exports;
class Kernel;

// A program's structure. Each begins with its size; null if that is another one.
uint8_t *ToolhelpStructure(const Kernel &kernel, uint32_t pointer, uint32_t size);
void StoreName(uint8_t *at, std::string_view name, size_t room);

// Of the functions, by the file they are in
void AddToolhelpInsides(Exports &table); // toolhelp_insides.cpp
void AddToolhelpNotices(Exports &table); // notices.cpp
void AddToolhelpCatchers(Exports &table); // catchers.cpp

} // namespace neo3x
