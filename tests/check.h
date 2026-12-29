// SPDX-License-Identifier: GPL-2.0-or-later
// What the tests written in C++ share: checks that end the test with a
// message, and a main program that runs each test in its own process.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <type_traits>
#include <unistd.h>

[[noreturn]] inline void Failed(const char *file, int line, const std::string &what)
{
    std::fprintf(stderr, "%s:%d: %s\n", file, line, what.c_str());
    std::_Exit(1);
}

template <typename T> std::string Shown(const T &value)
{
    if constexpr (std::is_convertible_v<T, std::string>)
        return "\"" + std::string(value) + "\"";
    else
        return std::to_string(value);
}

template <typename A, typename B>
void CheckEqual(const char *file, int line, const char *text, const A &actual, const B &expected)
{
    bool same;
    if constexpr (std::is_integral_v<A> && std::is_integral_v<B>)
        same = int64_t(actual) == int64_t(expected);
    else
        same = actual == expected;
    if (!same)
        Failed(file, line, std::string(text) + ": got " + Shown(actual) + ", expected " + Shown(expected));
}

#define CHECK(condition) ((condition) ? (void)0 : Failed(__FILE__, __LINE__, #condition))
#define CHECK_MESSAGE(condition, message) ((condition) ? (void)0 : Failed(__FILE__, __LINE__, message))
#define EQUAL(actual, expected) CheckEqual(__FILE__, __LINE__, #actual, actual, expected)

struct Test
{
    const char *name;
    void (*run)();
};

// Runs every test, or, with a name, that one in this process (for a debugger).
template <size_t Count> int RunTests(const Test (&tests)[Count], const char *only)
{
    int failures = 0, ran = 0;
    for (const Test &test : tests)
    {
        if (only)
        {
            if (!std::strcmp(only, test.name))
                return test.run(), 0;
            continue;
        }
        ++ran;
        std::fflush(nullptr);
        const pid_t child = fork();
        if (!child)
        {
            alarm(30); // a guest that never comes back
            test.run();
            std::fflush(nullptr);
            std::_Exit(0);
        }
        int status = 0;
        waitpid(child, &status, 0);
        const bool good = WIFEXITED(status) && !WEXITSTATUS(status);
        failures += !good;
        if (good)
            std::printf("ok   %s\n", test.name);
        else if (WIFSIGNALED(status))
            std::printf("FAIL %s: signal %d (%s)\n", test.name, WTERMSIG(status), strsignal(WTERMSIG(status)));
        else
            std::printf("FAIL %s: exit code %d\n", test.name, WEXITSTATUS(status));
    }
    std::printf("%d tests, %d failed\n", ran, failures);
    return failures || !ran;
}
