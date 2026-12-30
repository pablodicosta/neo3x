// SPDX-License-Identifier: GPL-2.0-or-later
// Writes whole files in a thread of its own. Linux keeps what is written in
// memory, but while the disk is busy it can still hold up the writer for many
// seconds, and Windows would stand still for so long.
#pragma once
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

namespace neo3x
{

class LateWriter
{
  public:
    LateWriter();
    ~LateWriter() { End(); }
    LateWriter(const LateWriter &) = delete;
    LateWriter &operator=(const LateWriter &) = delete;

    // The text is all that the file has from now on. Closes the descriptor.
    void Write(const std::filesystem::path &file, int descriptor, std::string text);
    // Waits until all of the file is written.
    void Await(const std::filesystem::path &file);
    // Waits for all files. Nothing is written after that.
    void End();

  private:
    struct Job
    {
        std::filesystem::path file;
        int descriptor;
        std::string text;
    };
    void Work();
    static void WriteOut(const Job &job);

    std::mutex mutex;
    std::condition_variable changed;
    std::deque<Job> jobs;
    bool at_work = false; // on the first of them
    bool ended = false;
    std::thread thread;
};

} // namespace neo3x
