// SPDX-License-Identifier: GPL-2.0-or-later
// Setup programs made with Microsoft's toolkit cannot replace a file that Windows
// uses. They write what is left to do into _MSSETUP.BAT, and have Windows end, a small
// program of DOS do it, and Windows start again. neo3x runs no programs of DOS, but does
// what this one does (measured: docs/KERNEL.md, "Windows starts again").
#pragma once
#include <string>

namespace neo3x
{

class Files;

// False if this program, a full path, is another one. Then nothing was done.
bool FinishSetup(const Files &files, const std::string &program);

} // namespace neo3x
