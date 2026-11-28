/* Copyright 2026 Ian Boisvert */
#ifndef HAVE_NODESTRUCTOR_H
#define HAVE_NODESTRUCTOR_H

#include <array>
#include <cstddef>
#include <new>
#include <utility>

/**
 * Holds a `T` that is constructed in place and never destroyed.
 *
 * Use it for a function-local static that must outlive everything else,
 * such as a singleton:
 *
 *     Foo &Foo::Instance()
 *     {
 *         static NoDestructor<Foo> instance;
 *         return *instance;
 *     }
 *
 * The object is built the first time control passes through the declaration,
 * not before `main()`, so it doesn't depend on the order in which other files'
 * globals are initialized, and an exception from its constructor can be caught.
 * It is never destroyed, so code that runs at exit, such as another global's
 * destructor or an `atexit()` handler, can still use it. Its memory stays
 * reachable from static storage, so leak checkers don't report it.
 */
template <class T>
class NoDestructor
{
public:
    template <class... Args>
    explicit NoDestructor(Args &&...args):
        ptr_(new (storage_.data()) T(std::forward<Args>(args)...))
    {
        // empty
    }

    NoDestructor(const NoDestructor &) = delete;
    NoDestructor &operator=(const NoDestructor &) = delete;
    NoDestructor(NoDestructor &&) = delete;
    NoDestructor &operator=(NoDestructor &&) = delete;

    /** Leaves the `T` alive: that is the point of the class */
    ~NoDestructor() = default;

    T &operator*() { return *ptr_; }
    const T &operator*() const { return *ptr_; }
    T *operator->() { return ptr_; }
    const T *operator->() const { return ptr_; }
    T *get() { return ptr_; }
    const T *get() const { return ptr_; }

private:
    alignas(T) std::array<std::byte, sizeof(T)> storage_{};
    // The pointer placement new returned, so that reaching the object needs no
    // reinterpret_cast or std::launder
    T *ptr_;
};

#endif
