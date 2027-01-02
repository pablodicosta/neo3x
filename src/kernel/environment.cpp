// SPDX-License-Identifier: GPL-2.0-or-later
// The environment that DOS gives Windows, and Windows its programs. On a PC it comes from C:\AUTOEXEC.BAT, where setup
// programs add their folder to PATH, and lines with SET. neo3x reads these lines. What else such a file starts are
// programs of DOS, and has no effect, SHARE included: what that is for is always there (src/dos/sharing.cpp).
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "dos/disk.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

using Variables = std::vector<std::pair<std::string, std::string>>; // in the order in which they were set

std::string ValueOf(const Variables &variables, const std::string &name)
{
    const auto found = std::find_if(variables.begin(), variables.end(), [&](const auto &one) { return one.first == name; });
    return found == variables.end() ? "" : found->second;
}

// As SET does it: without a value the variable goes.
void Set(Variables &variables, const std::string &name, const std::string &value)
{
    const auto found = std::find_if(variables.begin(), variables.end(), [&](const auto &one) { return one.first == name; });
    if (value.empty())
    {
        if (found != variables.end())
            variables.erase(found);
    }
    else if (found != variables.end())
        found->second = value;
    else
        variables.emplace_back(name, value);
}

// With the values of variables in place of %NAME%
std::string WithValues(const Variables &variables, std::string_view text)
{
    std::string result;
    for (;;)
    {
        const size_t first = text.find('%'), second = first == std::string_view::npos ? first : text.find('%', first + 1);
        if (second == std::string_view::npos)
            return result.append(text);
        result.append(text.substr(0, first)) += ValueOf(variables, UpperCase(text.substr(first + 1, second - first - 1)));
        text.remove_prefix(second + 1);
    }
}

void Obey(Variables &variables, std::string_view line)
{
    constexpr std::string_view Blank = " \t\r\n\x1a";
    const size_t begin = line.find_first_not_of(" \t@"), end = line.find_last_not_of(Blank);
    if (begin == std::string_view::npos || end == std::string_view::npos || end < begin)
        return;
    line = line.substr(begin, end - begin + 1);
    const size_t word = std::min(line.find_first_of(" \t=;"), line.size());
    const std::string command = UpperCase(line.substr(0, word));
    std::string_view rest = line.substr(word);
    if (command == "PATH")
    {
        rest.remove_prefix(std::min(rest.find_first_not_of(" \t="), rest.size()));
        if (!rest.empty())
            Set(variables, command, rest == ";" ? "" : UpperCase(WithValues(variables, rest)));
    }
    else if (command == "SET")
    {
        rest.remove_prefix(std::min(rest.find_first_not_of(" \t"), rest.size()));
        const size_t equals = rest.find('=');
        if (equals != std::string_view::npos && equals)
            Set(variables, UpperCase(rest.substr(0, equals)), WithValues(variables, rest.substr(equals + 1)));
    }
}

} // namespace

std::vector<std::string> Kernel::DosVariables()
{
    Variables variables = {{"PATH", WindowsDirectory}, {"TEMP", std::string(WindowsDirectory) + "\\TEMP"}};
    const std::vector<uint8_t> batch = dos.files.Contents("C:\\AUTOEXEC.BAT");
    std::istringstream lines(std::string(batch.begin(), batch.end()));
    for (std::string line; std::getline(lines, line);)
        Obey(variables, line);
    std::istringstream path(ValueOf(variables, "PATH"));
    path_folders.clear();
    for (std::string folder; std::getline(path, folder, ';');)
        if (folder.size() > 1)
            path_folders.push_back(folder.size() > 3 && folder.back() == '\\' ? folder.substr(0, folder.size() - 1) : folder);
    std::vector<std::string> texts;
    std::transform(variables.begin(), variables.end(), std::back_inserter(texts), [](const auto &one) { return one.first + "=" + one.second; });
    texts.push_back(std::string("windir=") + WindowsDirectory); // Windows adds this one itself
    return texts;
}

} // namespace neo3x
