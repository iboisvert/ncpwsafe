/* Copyright 2023 Ian Boisvert */
#ifndef HAVE_POLICY_H
#define HAVE_POLICY_H

#include <cassert>
#include <cstddef>
#include <string>

/**
 * Password policy for an account
 */
class PasswordPolicy
{
public:
    // If these enumerators ever become non-consecutive
    // then Composition::COUNT and COMPOSITION_COUNT will need to be redefined,
    // and the casts from an index to a Composition replaced.
    // To support POLICY field of pwsafe v3+ db, define a map
    // from flags to a specific Composition enumerator
    enum class Composition
    {
        ALPHA_DIGIT_SYMBOL,
        ALPHA_DIGIT,
        ETR_ALPHA_DIGIT_SYMBOL,
        DIGIT,
        HEX_DIGIT,
        COUNT
    };
    /** The number of compositions, for loops and range checks */
    static constexpr size_t COMPOSITION_COUNT = static_cast<size_t>(Composition::COUNT);

    static const char *GetName(Composition composition);

    PasswordPolicy(Composition composition, size_t length):
        composition(composition), length(length)
    {
        assert(length > 0);
    }

    PasswordPolicy() : PasswordPolicy(Composition::ALPHA_DIGIT_SYMBOL, /*length*/20) {}

    const char *GetName();

    std::string MakePassword();

private:
    Composition composition;
    size_t length;
};

#endif