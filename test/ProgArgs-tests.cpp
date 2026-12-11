/* Copyright 2026 Ian Boisvert */
#include <stdexcept>
#include <gtest/gtest.h>
#include "ProgArgs.h"
#include "FreedMemoryWatch.h"

namespace
{
constexpr const char *SECRET = "pw-53-a-password-that-is-on-the-heap";
}

TEST(ProgArgsTest, PasswordIsZeroedWhenFreed)
{
    // #53: main() zeroed the password read from --password-file or the prompt only once
    // PWSafeApp::Init() had returned, so an exception in it freed the password as it was
    FreedMemoryWatch watch(SECRET);
    {
        InputProgArgs input;
        input.password_.emplace(SECRET);
        const ProgArgs args(input);
        EXPECT_EQ(args.password_, SECRET);
        ProgArgs copy;
        copy = args;
    }
    EXPECT_FALSE(watch.Found());
}

TEST(ProgArgsTest, PasswordIsZeroedWhenAnExceptionUnwinds)
{
    FreedMemoryWatch watch(SECRET);
    try
    {
        InputProgArgs input;
        input.password_.emplace(SECRET);
        ProgArgs args(input);
        throw std::runtime_error("error");
    }
    catch (const std::runtime_error &)
    {
    }
    EXPECT_FALSE(watch.Found());
}
