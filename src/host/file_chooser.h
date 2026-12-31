// SPDX-License-Identifier: GPL-2.0-or-later
// The desktop's own dialog for choosing files, through its portal
// (org.freedesktop.portal.FileChooser), which every Linux desktop has.
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace neo3x
{

struct FileQuestion
{
    std::string title;
    bool folder = false; // one folder, not files
    // Which files are shown first, as "*.iso"; upper and lower case count as the same
    std::string kind;
    std::vector<std::string> patterns;
};

// Shows the dialog and comes back at once. The answer comes in a thread of its own: the
// files, nothing if the user gave up, or an error if there is no such dialog.
void AskForFiles(const FileQuestion &question, const std::function<void(const std::vector<std::filesystem::path> &files, const std::string &error)> &answer);

} // namespace neo3x
