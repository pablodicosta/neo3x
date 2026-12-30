// SPDX-License-Identifier: GPL-2.0-or-later
#include "dos/late_writer.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <thread>
#include <unistd.h>
#include <utility>

namespace neo3x
{

LateWriter::LateWriter() : thread([this] { Work(); }) {}

void LateWriter::Write(const std::filesystem::path &file, int descriptor, std::string text)
{
    const std::lock_guard lock(mutex);
    const auto waiting = std::find_if(jobs.begin() + at_work, jobs.end(), [&](const Job &job) { return job.file == file; });
    if (ended || waiting != jobs.end())
        close(descriptor);
    if (ended)
        return;
    if (waiting != jobs.end())
        waiting->text = std::move(text);
    else
        jobs.push_back({file, descriptor, std::move(text)});
    changed.notify_all();
}

void LateWriter::Await(const std::filesystem::path &file)
{
    std::unique_lock lock(mutex);
    changed.wait(lock, [&] { return std::none_of(jobs.begin(), jobs.end(), [&](const Job &job) { return job.file == file; }); });
}

void LateWriter::End()
{
    std::unique_lock lock(mutex);
    ended = true;
    changed.notify_all();
    changed.wait(lock, [this] { return jobs.empty(); });
}

LateWriter::~LateWriter()
{
    End();
    thread.join();
}

void LateWriter::Work()
{
    std::unique_lock lock(mutex);
    for (;;)
    {
        changed.wait(lock, [this] { return ended || !jobs.empty(); });
        if (jobs.empty())
            return;
        at_work = true;
        const Job &job = jobs.front(); // it stays where it is when others come
        lock.unlock();
        WriteOut(job);
        lock.lock();
        at_work = false;
        jobs.pop_front();
        changed.notify_all();
    }
}

void LateWriter::WriteOut(const Job &job)
{
    // The size last, and only if it has to be: ext4 waits for the disk then.
    const auto size = ssize_t(job.text.size());
    const ssize_t written = pwrite(job.descriptor, job.text.data(), job.text.size(), 0);
    int error = written < 0 ? errno : written < size ? ENOSPC : 0;
    struct stat status;
    if (!error && (fstat(job.descriptor, &status) || (status.st_size > size && ftruncate(job.descriptor, size))))
        error = errno;
    close(job.descriptor);
    if (error)
        std::fprintf(stderr, "neo3x: could not write %s: %s. What was changed in it last is lost.\n", job.file.c_str(),
                     std::strerror(error));
}

} // namespace neo3x
