/* Copyright 2026 Ian Boisvert */
#include "FreedMemoryWatch.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <new>

// The replacement operators below keep the size of each block in a header in front of it,
// so that the unsized operator delete can check the whole block

namespace
{
std::atomic<const char *> g_text{nullptr};
std::size_t g_text_len = 0;
std::atomic<bool> g_found{false};

constexpr std::size_t HEADER_SIZE = alignof(std::max_align_t);
static_assert(HEADER_SIZE >= sizeof(std::size_t), "the header holds the block size");

void *Allocate(std::size_t size)
{
    void *block = std::malloc(HEADER_SIZE + (size == 0 ? 1 : size));
    if (block == nullptr)
    {
        throw std::bad_alloc();
    }
    std::memcpy(block, &size, sizeof(size));
    return static_cast<char *>(block) + HEADER_SIZE;
}

void Free(void *p) noexcept
{
    if (p == nullptr)
    {
        return;
    }
    char *block = static_cast<char *>(p) - HEADER_SIZE;
    const char *text = g_text.load();
    if (text != nullptr)
    {
        std::size_t size = 0;
        std::memcpy(&size, block, sizeof(size));
        const char *begin = static_cast<const char *>(p);
        if (std::search(begin, begin + size, text, text + g_text_len) != begin + size)
        {
            g_found = true;
        }
    }
    std::free(block);
}
}  // namespace

FreedMemoryWatch::FreedMemoryWatch(const char *text)
{
    assert(g_text.load() == nullptr && "one watch at a time");
    g_text_len = std::strlen(text);
    g_found = false;
    g_text = text;
}

FreedMemoryWatch::~FreedMemoryWatch()
{
    g_text = nullptr;
}

bool FreedMemoryWatch::Found() const
{
    return g_found.load();
}

#ifdef _MSC_VER
// The replacements don't repeat the SAL annotations of the declarations in <new>
#pragma warning(disable : 28251)
#endif

// Every form but the aligned ones, which keep their own allocation: the library's own forms
// don't always call the single-object ones (AddressSanitizer replaces them all)
void *operator new(std::size_t size)
{
    return Allocate(size);
}

void *operator new[](std::size_t size)
{
    return Allocate(size);
}

void *operator new(std::size_t size, const std::nothrow_t &) noexcept
{
    try
    {
        return Allocate(size);
    }
    catch (const std::bad_alloc &)
    {
        return nullptr;
    }
}

void *operator new[](std::size_t size, const std::nothrow_t &) noexcept
{
    return operator new(size, std::nothrow);
}

void operator delete(void *p) noexcept
{
    Free(p);
}

void operator delete[](void *p) noexcept
{
    Free(p);
}

void operator delete(void *p, std::size_t) noexcept
{
    Free(p);
}

void operator delete[](void *p, std::size_t) noexcept
{
    Free(p);
}

void operator delete(void *p, const std::nothrow_t &) noexcept
{
    Free(p);
}

void operator delete[](void *p, const std::nothrow_t &) noexcept
{
    Free(p);
}
