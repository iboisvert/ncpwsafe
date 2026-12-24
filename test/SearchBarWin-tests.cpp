/* Copyright 2026 Ian Boisvert */
#include <string>
#include <gtest/gtest.h>
#include "SearchBarWin.h"

/** Accounts in the order of AccountRecords: sorted by group and title */
static AccountRecords Records()
{
    return AccountRecords{
        AccountRecord{{FT_TITLE, "Router"}, {FT_USER, "admin"}},
        AccountRecord{{FT_GROUP, "Banking"}, {FT_TITLE, "Chequing"}, {FT_USER, "alice"}},
        AccountRecord{{FT_GROUP, "Banking"}, {FT_TITLE, "Savings"}, {FT_USER, "alice"}},
        AccountRecord{{FT_GROUP, "Email"}, {FT_TITLE, "Work mail"}, {FT_NOTES, "VPN required"}},
    };
}

static const AccountRecord *Titled(const AccountRecords &records, const std::string &title)
{
    for (const AccountRecord &record : records)
    {
        if (title == record.GetField(FT_TITLE, ""))
            return &record;
    }
    return nullptr;
}

static std::string Title(const AccountRecord *record)
{
    return record == nullptr ? "<none>" : record->GetField(FT_TITLE, "");
}

TEST(FindNextMatchTest, FindsTheNextMatchAfterTheSelection)
{
    const AccountRecords records = Records();
    EXPECT_EQ(Title(FindNextMatch(records, Titled(records, "Chequing"), "ALICE")), "Savings");
    EXPECT_EQ(Title(FindNextMatch(records, Titled(records, "Router"), "vpn")), "Work mail");
}

TEST(FindNextMatchTest, WrapsAround)
{
    const AccountRecords records = Records();
    EXPECT_EQ(Title(FindNextMatch(records, Titled(records, "Savings"), "alice")), "Chequing");
}

TEST(FindNextMatchTest, StaysOnTheOnlyMatch)
{
    const AccountRecords records = Records();
    EXPECT_EQ(Title(FindNextMatch(records, Titled(records, "Router"), "router")), "Router");
}

TEST(FindNextMatchTest, StartsAtTheFirstAccountWithoutASelection)
{
    // A group heading is selected
    const AccountRecords records = Records();
    EXPECT_EQ(Title(FindNextMatch(records, nullptr, "alice")), "Chequing");
    EXPECT_EQ(Title(FindNextMatch(records, nullptr, "router")), "Router");
}

TEST(FindNextMatchTest, NoMatch)
{
    const AccountRecords records = Records();
    EXPECT_EQ(Title(FindNextMatch(records, Titled(records, "Router"), "nothing")), "<none>");
    EXPECT_EQ(Title(FindNextMatch(AccountRecords{}, nullptr, "x")), "<none>");
}
