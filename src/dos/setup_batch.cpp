// SPDX-License-Identifier: GPL-2.0-or-later
#include "dos/setup_batch.h"
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>
#include "dos/disk.h"
#include "dos/files.h"

namespace neo3x
{

namespace
{

// Also a file that is read-only
void Delete(const Files &files, const std::string &full)
{
    files.SetAttributes(full, Archive);
    files.Remove(full);
}

// One of the three commands that there are; false for any other
bool Do(const Files &files, const std::string &line)
{
    std::string command, first, second, full;
    std::istringstream(line) >> command >> first >> second;
    command = UpperCase(command);
    if (command.empty())
        return true;
    if (Files::FullPath({}, first, full) || (command != "DEL" && command != "REN" && command != "RMDIR"))
        return false;
    if (command == "RMDIR")
        files.RemoveDirectory(full);
    else if (command == "DEL")
        Delete(files, full);
    else if (std::string target; !Files::FullPath({}, full.substr(0, full.rfind('\\') + 1) + second, target) && files.Exists(full))
    {
        Delete(files, target);
        files.Rename(full, target);
    }
    return true;
}

} // namespace

bool FinishSetup(const Files &files, const std::string &program)
{
    std::string full;
    if (Files::FullPath({}, program, full))
        return false;
    const std::string folder = full.substr(0, full.rfind('\\') + 1), name = full.substr(folder.size()), batch = folder + "_MSSETUP.BAT";
    if ((name != "_MSRSTRT.EXE" && name != "_MSSETUP.EXE") || !files.Exists(batch))
        return false;
    const std::vector<uint8_t> text = files.Contents(batch);
    std::istringstream lines(std::string(text.begin(), text.end()));
    for (std::string line; std::getline(lines, line) && Do(files, line);)
        ;
    Delete(files, batch);
    Delete(files, full);
    return true;
}

} // namespace neo3x
