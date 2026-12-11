/* Copyright 2026 Ian Boisvert */
#ifndef HAVE_FREEDMEMORYWATCH_H
#define HAVE_FREEDMEMORYWATCH_H

#include <cstddef>

/**
 * Checks the memory that `operator delete` frees, while it is in scope, for a text that
 * should have been zeroed before it was freed, such as a password.
 *
 * The unit tests replace the global `operator new` and `operator delete`
 * (`FreedMemoryWatch.cpp`) to do this. Only one watch can be in scope at a time.
 * Construct the text that is watched for so that no copy of it is freed unzeroed by the
 * test itself: a string literal, not a `std::string`, and not an `initializer_list` of
 * fields, whose temporaries are freed as they are.
 */
class FreedMemoryWatch
{
public:
    /** Watch for `text`, which must outlive the watch */
    explicit FreedMemoryWatch(const char *text);
    ~FreedMemoryWatch();
    FreedMemoryWatch(const FreedMemoryWatch &) = delete;
    FreedMemoryWatch &operator=(const FreedMemoryWatch &) = delete;

    /** `true` if a block that `operator delete` freed since the watch began held the text */
    bool Found() const;
};

#endif  // #ifndef HAVE_FREEDMEMORYWATCH_H
