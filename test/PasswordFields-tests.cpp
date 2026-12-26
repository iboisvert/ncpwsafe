/* Copyright 2026 Ian Boisvert */
#include <gtest/gtest.h>
#include "PasswordFields.h"

TEST(PasswordFieldsTest, HiddenPasswordMustMatchConfirmation)
{
    EXPECT_EQ(CheckNewPassword("secret", "secret", /*shown*/ false), NewPasswordCheck::OK);
    EXPECT_EQ(CheckNewPassword("secret", "secrte", /*shown*/ false), NewPasswordCheck::MISMATCH);
    EXPECT_EQ(CheckNewPassword("secret", "", /*shown*/ false), NewPasswordCheck::MISMATCH);
}

TEST(PasswordFieldsTest, ShownPasswordNeedsNoConfirmation)
{
    // The confirmation field is taken out of the dialog while the password is shown
    EXPECT_EQ(CheckNewPassword("secret", "", /*shown*/ true), NewPasswordCheck::OK);
    EXPECT_EQ(CheckNewPassword("secret", "something else", /*shown*/ true), NewPasswordCheck::OK);
}

TEST(PasswordFieldsTest, EmptyPasswordMustBeConfirmed)
{
    EXPECT_EQ(CheckNewPassword("", "", /*shown*/ false), NewPasswordCheck::EMPTY);
    EXPECT_EQ(CheckNewPassword("", "", /*shown*/ true), NewPasswordCheck::EMPTY);
    // A mismatch is reported first
    EXPECT_EQ(CheckNewPassword("", "x", /*shown*/ false), NewPasswordCheck::MISMATCH);
}
