/* Copyright 2026 Ian Boisvert */
#include <algorithm>
#include <string>
#include <vector>
#include <gtest/gtest.h>

#include "Merge.h"
#include "MergeDbCommand.h"

namespace
{

/** A UUID made of `n`, e.g. "00000000000000000000000000000001" */
std::string Uuid(int n)
{
    std::string uuid = std::to_string(n);
    return std::string(32 - uuid.size(), '0') + uuid;
}

AccountRecord Account(int uuid, const char *group, const char *title, const char *user = "user",
                      const char *password = "password")
{
    return AccountRecord{{FT_UUID, Uuid(uuid)}, {FT_GROUP, group}, {FT_TITLE, title}, {FT_USER, user},
                         {FT_PASSWORD, password}};
}

AccountRecord With(AccountRecord rec, uint8_t type, const char *value)
{
    rec.SetField(type, value);
    return rec;
}

/** The UUIDs of the records, in order */
std::vector<std::string> Uuids(const AccountRecords &records)
{
    std::vector<std::string> uuids;
    for (const AccountRecord &rec : records)
    {
        uuids.emplace_back(rec.GetField(FT_UUID, ""));
    }
    return uuids;
}

const AccountRecord *FindRecord(const MergeResult &result, int uuid)
{
    auto it = std::find_if(result.records.begin(), result.records.end(),
                           [&](const AccountRecord &rec) { return rec.GetField(FT_UUID, "") == Uuid(uuid); });
    return it == result.records.end() ? nullptr : &*it;
}

const MergedAccount *FindAccount(const MergeResult &result, int uuid)
{
    auto it = std::find_if(result.accounts.begin(), result.accounts.end(),
                           [&](const MergedAccount &account) { return account.uuid == Uuid(uuid); });
    return it == result.accounts.end() ? nullptr : &*it;
}

const MergeFiles FILES{"accounts.dat", "laptop.dat", "phone.dat", "merged.dat"};

}  // namespace

// Field by field

TEST(MergeTest, UnchangedInBoth)
{
    const AccountRecord rec = Account(1, "Banking", "Chequing");
    MergeResult result = Merge({rec}, {rec}, {rec});
    EXPECT_TRUE(result.conflicts.empty());
    EXPECT_TRUE(result.accounts.empty());
    EXPECT_EQ(result.unchanged, 1u);
    ASSERT_EQ(result.records.size(), 1u);
    EXPECT_EQ(*result.records.begin(), rec);
}

TEST(MergeTest, ChangedInLhs)
{
    const AccountRecord rec = Account(1, "Banking", "Chequing");
    MergeResult result = Merge({rec}, {With(rec, FT_PASSWORD, "new")}, {rec});
    EXPECT_TRUE(result.conflicts.empty());
    EXPECT_STREQ(FindRecord(result, 1)->GetField(FT_PASSWORD), "new");
    const MergedAccount *account = FindAccount(result, 1);
    ASSERT_NE(account, nullptr);
    EXPECT_EQ(account->change, MergedAccount::Change::CHANGED);
    ASSERT_EQ(account->fields.size(), 1u);
    EXPECT_EQ(account->fields[0].type, FT_PASSWORD);
    EXPECT_EQ(account->fields[0].source, MergeSource::LHS);
    EXPECT_EQ(account->fields[0].was, "");  // Not the old password
    EXPECT_EQ(result.unchanged, 0u);
}

TEST(MergeTest, ChangedInRhs)
{
    const AccountRecord rec = Account(1, "Banking", "Chequing");
    MergeResult result = Merge({rec}, {rec}, {With(rec, FT_USER, "bob")});
    EXPECT_TRUE(result.conflicts.empty());
    EXPECT_STREQ(FindRecord(result, 1)->GetField(FT_USER), "bob");
    ASSERT_EQ(FindAccount(result, 1)->fields.size(), 1u);
    EXPECT_EQ(FindAccount(result, 1)->fields[0].source, MergeSource::RHS);
}

TEST(MergeTest, ChangedInBothToTheSameValue)
{
    const AccountRecord rec = Account(1, "Banking", "Chequing");
    const AccountRecord changed = With(rec, FT_PASSWORD, "new");
    MergeResult result = Merge({rec}, {changed}, {changed});
    EXPECT_TRUE(result.conflicts.empty());
    EXPECT_STREQ(FindRecord(result, 1)->GetField(FT_PASSWORD), "new");
    ASSERT_EQ(FindAccount(result, 1)->fields.size(), 1u);
    EXPECT_EQ(FindAccount(result, 1)->fields[0].source, MergeSource::BOTH);
}

TEST(MergeTest, ChangedInBothToDifferentValues)
{
    const AccountRecord rec = Account(1, "Banking", "Chequing");
    MergeResult result = Merge({rec}, {With(rec, FT_PASSWORD, "lhs")}, {With(rec, FT_PASSWORD, "rhs")});
    ASSERT_EQ(result.conflicts.size(), 1u);
    const MergeConflict &conflict = result.conflicts[0];
    EXPECT_EQ(conflict.kind, MergeConflict::Kind::FIELDS);
    EXPECT_EQ(conflict.group, "Banking");
    EXPECT_EQ(conflict.title, "Chequing");
    EXPECT_EQ(conflict.uuid, Uuid(1));
    EXPECT_FALSE(conflict.show_uuid);
    EXPECT_EQ(conflict.fields, std::vector<uint8_t>{FT_PASSWORD});
    EXPECT_EQ(result.ConflictCount(), 1u);
}

TEST(MergeTest, MissingFieldIsTheSameAsEmpty)
{
    // The initializer list keeps an empty value, which SetField() would remove
    const AccountRecord rec = Account(1, "Banking", "Chequing");
    const AccountRecord with_empty_url{{FT_UUID, Uuid(1)}, {FT_GROUP, "Banking"}, {FT_TITLE, "Chequing"},
                                   {FT_USER, "user"}, {FT_PASSWORD, "password"}, {FT_URL, ""}};
    MergeResult result = Merge({rec}, {with_empty_url}, {rec});
    EXPECT_TRUE(result.conflicts.empty());
    EXPECT_TRUE(result.accounts.empty());
    EXPECT_EQ(result.unchanged, 1u);
}

TEST(MergeTest, EmptiedFieldIsAChange)
{
    const AccountRecord rec = With(Account(1, "Banking", "Chequing"), FT_NOTES, "Main account");
    MergeResult result = Merge({rec}, {With(rec, FT_NOTES, "")}, {rec});
    EXPECT_TRUE(result.conflicts.empty());
    EXPECT_EQ(FindRecord(result, 1)->GetField(FT_NOTES), nullptr);
    ASSERT_EQ(FindAccount(result, 1)->fields.size(), 1u);
    EXPECT_EQ(FindAccount(result, 1)->fields[0].type, FT_NOTES);
}

TEST(MergeTest, ValuesAreComparedByteForByte)
{
    const AccountRecord rec = With(Account(1, "Banking", "Chequing"), FT_NOTES, "line 1\nline 2");
    MergeResult result = Merge({rec}, {With(rec, FT_NOTES, "line 1\r\nline 2")}, {With(rec, FT_USER, "USER")});
    EXPECT_TRUE(result.conflicts.empty());
    EXPECT_STREQ(FindRecord(result, 1)->GetField(FT_NOTES), "line 1\r\nline 2");
    EXPECT_STREQ(FindRecord(result, 1)->GetField(FT_USER), "USER");
}

TEST(MergeTest, FieldsFromBothCopies)
{
    const AccountRecord rec = Account(1, "Email", "Work mail");
    MergeResult result = Merge({rec}, {With(rec, FT_USER, "asmith")}, {With(rec, FT_NOTES, "VPN required")});
    EXPECT_TRUE(result.conflicts.empty());
    const AccountRecord *merged = FindRecord(result, 1);
    EXPECT_STREQ(merged->GetField(FT_USER), "asmith");
    EXPECT_STREQ(merged->GetField(FT_NOTES), "VPN required");
    const MergedAccount *account = FindAccount(result, 1);
    ASSERT_EQ(account->fields.size(), 2u);
    EXPECT_EQ(account->fields[0].type, FT_USER);
    EXPECT_EQ(account->fields[0].source, MergeSource::LHS);
    EXPECT_EQ(account->fields[1].type, FT_NOTES);
    EXPECT_EQ(account->fields[1].source, MergeSource::RHS);
}

TEST(MergeTest, RenameInOneCopyPasswordInTheOther)
{
    const AccountRecord rec = Account(1, "Work", "Build server");
    MergeResult result = Merge({rec}, {With(rec, FT_TITLE, "CI server")}, {With(rec, FT_PASSWORD, "new")});
    EXPECT_TRUE(result.conflicts.empty());
    const AccountRecord *merged = FindRecord(result, 1);
    EXPECT_STREQ(merged->GetField(FT_TITLE), "CI server");
    EXPECT_STREQ(merged->GetField(FT_PASSWORD), "new");
    const MergedAccount *account = FindAccount(result, 1);
    EXPECT_EQ(account->title, "CI server");
    ASSERT_EQ(account->fields.size(), 2u);
    EXPECT_EQ(account->fields[0].type, FT_TITLE);
    EXPECT_EQ(account->fields[0].was, "Build server");
    EXPECT_EQ(account->fields[1].type, FT_PASSWORD);
}

TEST(MergeTest, MovedToAnotherGroup)
{
    const AccountRecord rec = Account(1, "Work", "Build server");
    MergeResult result = Merge({rec}, {rec}, {With(rec, FT_GROUP, "")});
    EXPECT_TRUE(result.conflicts.empty());
    EXPECT_EQ(FindRecord(result, 1)->GetField(FT_GROUP), nullptr);
    ASSERT_EQ(FindAccount(result, 1)->fields.size(), 1u);
    EXPECT_EQ(FindAccount(result, 1)->fields[0].type, FT_GROUP);
    EXPECT_EQ(FindAccount(result, 1)->fields[0].was, "Work");
}

// Account by account

TEST(MergeTest, DeletedInRhs)
{
    const AccountRecord rec = Account(1, "Travel", "Hotel rewards");
    MergeResult result = Merge({rec}, {rec}, {});
    EXPECT_TRUE(result.conflicts.empty());
    EXPECT_EQ(result.records.size(), 0u);
    const MergedAccount *account = FindAccount(result, 1);
    ASSERT_NE(account, nullptr);
    EXPECT_EQ(account->change, MergedAccount::Change::DELETED);
    EXPECT_EQ(account->source, MergeSource::RHS);
    EXPECT_EQ(account->title, "Hotel rewards");
}

TEST(MergeTest, DeletedInLhs)
{
    const AccountRecord rec = Account(1, "Travel", "Hotel rewards");
    MergeResult result = Merge({rec}, {}, {rec});
    EXPECT_TRUE(result.conflicts.empty());
    EXPECT_EQ(result.records.size(), 0u);
    EXPECT_EQ(FindAccount(result, 1)->source, MergeSource::LHS);
}

TEST(MergeTest, DeletedInRhsChangedInLhs)
{
    const AccountRecord rec = Account(1, "Email", "Work mail");
    MergeResult result = Merge({rec}, {With(rec, FT_USER, "asmith")}, {});
    ASSERT_EQ(result.conflicts.size(), 1u);
    const MergeConflict &conflict = result.conflicts[0];
    EXPECT_EQ(conflict.kind, MergeConflict::Kind::DELETED_AND_CHANGED);
    EXPECT_EQ(conflict.deleted_in, MergeSource::RHS);
    EXPECT_EQ(conflict.fields, std::vector<uint8_t>{FT_USER});
}

TEST(MergeTest, DeletedInLhsChangedInRhs)
{
    const AccountRecord rec = Account(1, "Email", "Work mail");
    MergeResult result = Merge({rec}, {}, {With(rec, FT_PASSWORD, "new")});
    ASSERT_EQ(result.conflicts.size(), 1u);
    EXPECT_EQ(result.conflicts[0].kind, MergeConflict::Kind::DELETED_AND_CHANGED);
    EXPECT_EQ(result.conflicts[0].deleted_in, MergeSource::LHS);
    EXPECT_EQ(result.conflicts[0].fields, std::vector<uint8_t>{FT_PASSWORD});
}

TEST(MergeTest, DeletedInBoth)
{
    const AccountRecord rec = Account(1, "Travel", "Hotel rewards");
    MergeResult result = Merge({rec}, {}, {});
    EXPECT_TRUE(result.conflicts.empty());
    EXPECT_EQ(result.records.size(), 0u);
    EXPECT_EQ(FindAccount(result, 1)->source, MergeSource::BOTH);
}

TEST(MergeTest, AddedInLhs)
{
    const AccountRecord added = Account(2, "Travel", "Car rental");
    MergeResult result = Merge({}, {added}, {});
    EXPECT_TRUE(result.conflicts.empty());
    ASSERT_NE(FindRecord(result, 2), nullptr);
    EXPECT_EQ(*FindRecord(result, 2), added);
    EXPECT_EQ(FindAccount(result, 2)->change, MergedAccount::Change::ADDED);
    EXPECT_EQ(FindAccount(result, 2)->source, MergeSource::LHS);
}

TEST(MergeTest, AddedInRhs)
{
    const AccountRecord added = Account(2, "Streaming", "Netflix");
    MergeResult result = Merge({}, {}, {added});
    EXPECT_TRUE(result.conflicts.empty());
    EXPECT_EQ(*FindRecord(result, 2), added);
    EXPECT_EQ(FindAccount(result, 2)->source, MergeSource::RHS);
}

TEST(MergeTest, AddedInBothTheSame)
{
    const AccountRecord added = Account(2, "Streaming", "Netflix");
    MergeResult result = Merge({}, {added}, {added});
    EXPECT_TRUE(result.conflicts.empty());
    EXPECT_EQ(result.records.size(), 1u);
    EXPECT_EQ(FindAccount(result, 2)->source, MergeSource::BOTH);
    EXPECT_TRUE(result.same_names.empty());
}

TEST(MergeTest, AddedInBothDifferent)
{
    const AccountRecord added = With(Account(2, "Streaming", "Netflix"), FT_URL, "https://netflix.com");
    MergeResult result = Merge({}, {added}, {With(With(added, FT_PASSWORD, "other"), FT_URL, "")});
    ASSERT_EQ(result.conflicts.size(), 1u);
    const MergeConflict &conflict = result.conflicts[0];
    EXPECT_EQ(conflict.kind, MergeConflict::Kind::ADDED_DIFFERENT);
    EXPECT_EQ(conflict.title, "Netflix");
    EXPECT_EQ(conflict.fields, (std::vector<uint8_t>{FT_PASSWORD, FT_URL}));
}

TEST(MergeTest, OutputOrder)
{
    // Base's accounts in base's order, then those added in lhs, then in rhs, each in its file's order
    const AccountRecord b1 = Account(1, "Z", "last"), b2 = Account(2, "A", "first");
    MergeResult result = Merge({b1, b2}, {b1, Account(4, "M", "lhs 1"), b2, Account(3, "B", "lhs 2")},
                               {Account(6, "C", "rhs 1"), b2, Account(5, "A", "rhs 2"), b1});
    EXPECT_TRUE(result.conflicts.empty());
    EXPECT_EQ(Uuids(result.records), (std::vector<std::string>{Uuid(1), Uuid(2), Uuid(4), Uuid(3), Uuid(6), Uuid(5)}));
}

TEST(MergeTest, EveryConflictIsReported)
{
    const AccountRecord a = Account(1, "Banking", "Chequing"), b = Account(2, "Email", "Work mail");
    MergeResult result = Merge({a, b},
                               {With(With(a, FT_USER, "l"), FT_PASSWORD, "l"), With(b, FT_NOTES, "l")},
                               {With(With(a, FT_USER, "r"), FT_PASSWORD, "r")});
    ASSERT_EQ(result.conflicts.size(), 2u);
    EXPECT_EQ(result.conflicts[0].fields, (std::vector<uint8_t>{FT_USER, FT_PASSWORD}));
    EXPECT_EQ(result.conflicts[1].kind, MergeConflict::Kind::DELETED_AND_CHANGED);
    EXPECT_EQ(result.ConflictCount(), 3u);
}

TEST(MergeTest, ConflictShowsUuidWhenTheNameIsNotUnique)
{
    const AccountRecord a = Account(1, "Banking", "Chequing"), b = Account(2, "Banking", "Chequing");
    MergeResult result = Merge({a, b}, {With(a, FT_USER, "l"), b}, {With(a, FT_USER, "r"), b});
    ASSERT_EQ(result.conflicts.size(), 1u);
    EXPECT_TRUE(result.conflicts[0].show_uuid);
    EXPECT_EQ(result.conflicts[0].uuid, Uuid(1));
}

TEST(MergeTest, SameNameAddedInBothCopies)
{
    const AccountRecord base = Account(1, "Banking", "Chequing");
    MergeResult result = Merge({base}, {base, Account(2, "Streaming", "Netflix")},
                               {base, Account(3, "Streaming", "Netflix", "other")});
    EXPECT_TRUE(result.conflicts.empty());
    ASSERT_EQ(result.same_names.size(), 1u);
    const SameNameAccounts &same = result.same_names[0];
    EXPECT_EQ(same.group, "Streaming");
    EXPECT_EQ(same.title, "Netflix");
    ASSERT_EQ(same.accounts.size(), 2u);
    EXPECT_EQ(same.accounts[0].how, SameNameAccounts::Origin::How::ADDED);
    EXPECT_EQ(same.accounts[0].source, MergeSource::LHS);
    EXPECT_EQ(same.accounts[1].source, MergeSource::RHS);
}

TEST(MergeTest, SameNameByRenaming)
{
    const AccountRecord a = Account(1, "Banking", "Chequing"), b = Account(2, "Banking", "Savings");
    MergeResult result = Merge({a, b}, {a, b}, {a, With(b, FT_TITLE, "Chequing")});
    ASSERT_EQ(result.same_names.size(), 1u);
    ASSERT_EQ(result.same_names[0].accounts.size(), 2u);
    EXPECT_EQ(result.same_names[0].accounts[0].how, SameNameAccounts::Origin::How::IN_BASE);
    EXPECT_EQ(result.same_names[0].accounts[1].how, SameNameAccounts::Origin::How::RENAMED);
    EXPECT_EQ(result.same_names[0].accounts[1].source, MergeSource::RHS);
}

TEST(MergeTest, SameNameNewPairAtBasesCount)
{
    // Two accounts are named Banking/Card in base and after the merge, but not the same two
    const AccountRecord a = Account(1, "Banking", "Card"), b = Account(2, "Banking", "Card");
    MergeResult result = Merge({a, b}, {With(a, FT_TITLE, "Old card"), b}, {a, b, Account(3, "Banking", "Card")});
    ASSERT_EQ(result.same_names.size(), 1u);
    ASSERT_EQ(result.same_names[0].accounts.size(), 2u);
    EXPECT_EQ(result.same_names[0].accounts[1].how, SameNameAccounts::Origin::How::ADDED);
}

TEST(MergeTest, SameNameRenamedInBothCopies)
{
    // lhs moved it to the group, rhs gave it the title
    const AccountRecord a = Account(1, "Ops", "Build"), b = Account(2, "Work", "Server");
    MergeResult result = Merge({a, b}, {a, With(b, FT_GROUP, "Ops")}, {a, With(b, FT_TITLE, "Build")});
    ASSERT_EQ(result.same_names.size(), 1u);
    ASSERT_EQ(result.same_names[0].accounts.size(), 2u);
    EXPECT_EQ(result.same_names[0].accounts[1].how, SameNameAccounts::Origin::How::RENAMED);
    EXPECT_EQ(result.same_names[0].accounts[1].source, MergeSource::BOTH);
    EXPECT_EQ(MergeDbCommand::FormatWarnings(result, FILES),
              "Warning: 2 accounts are named Ops/Build, in base and renamed in both copies.\n"
              "Open merged.dat and rename or delete one of them.\n");
}

TEST(MergeTest, SameNameAlreadyInBaseIsNotWarnedAbout)
{
    const AccountRecord a = Account(1, "Banking", "Chequing"), b = Account(2, "Banking", "Chequing");
    MergeResult result = Merge({a, b}, {a, b}, {With(a, FT_USER, "r"), b});
    EXPECT_TRUE(result.same_names.empty());
}

TEST(MergeTest, MergedRecordsAreCopies)
{
    const AccountRecord rec = Account(1, "Banking", "Chequing");
    AccountRecords base{rec};
    MergeResult result = Merge(base, {rec}, {rec});
    base.Wipe();
    EXPECT_STREQ(FindRecord(result, 1)->GetField(FT_PASSWORD), "password");
}

// The database password

TEST(MergeTest, DbPasswordUnchanged)
{
    MergeResult result;
    EXPECT_EQ(MergeDbPassword("base", "base", "base", result), "base");
    EXPECT_FALSE(result.password_source);
    EXPECT_TRUE(result.conflicts.empty());
}

TEST(MergeTest, DbPasswordChangedInOneCopy)
{
    MergeResult lhs, rhs;
    EXPECT_EQ(MergeDbPassword("base", "new", "base", lhs), "new");
    EXPECT_EQ(lhs.password_source, MergeSource::LHS);
    EXPECT_EQ(MergeDbPassword("base", "base", "new", rhs), "new");
    EXPECT_EQ(rhs.password_source, MergeSource::RHS);
}

TEST(MergeTest, DbPasswordChangedInBoth)
{
    MergeResult same, different;
    EXPECT_EQ(MergeDbPassword("base", "new", "new", same), "new");
    EXPECT_EQ(same.password_source, MergeSource::BOTH);
    EXPECT_TRUE(same.conflicts.empty());

    EXPECT_EQ(MergeDbPassword("base", "lhs", "rhs", different), "base");
    EXPECT_FALSE(different.password_source);
    ASSERT_EQ(different.conflicts.size(), 1u);
    EXPECT_EQ(different.conflicts[0].kind, MergeConflict::Kind::DB_PASSWORD);
}

// Checking the input

TEST(MergeDbCommandTest, CheckRecords)
{
    EXPECT_EQ(MergeDbCommand::CheckRecords({Account(1, "A", "a"), Account(2, "A", "b")}, "x.dat"), "");
    EXPECT_EQ(MergeDbCommand::CheckRecords({}, "x.dat"), "");
}

TEST(MergeDbCommandTest, CheckRecordsWithoutUuid)
{
    // Password Safe V1
    const std::string problem = MergeDbCommand::CheckRecords({AccountRecord{{FT_TITLE, "a"}}}, "old.dat");
    EXPECT_EQ(problem.rfind("old.dat has accounts without a UUID", 0), 0u) << problem;
    EXPECT_NE(problem.find("save it with ^S"), std::string::npos) << problem;
}

TEST(MergeDbCommandTest, CheckRecordsWithTheSameUuid)
{
    EXPECT_EQ(MergeDbCommand::CheckRecords({Account(1, "A", "a"), Account(2, "", "c"), Account(1, "B", "b")}, "x.dat"),
              "x.dat has two accounts with the UUID " + Uuid(1) + ": A/a and B/b");
}

// The report

TEST(MergeDbCommandTest, FieldName)
{
    EXPECT_EQ(MergeDbCommand::FieldName(FT_GROUP), "Group");
    EXPECT_EQ(MergeDbCommand::FieldName(FT_EMAIL), "Email");
    EXPECT_EQ(MergeDbCommand::FieldName(0x65), "Field 0x65");
    EXPECT_EQ(MergeDbCommand::FieldName(0x0a), "Field 0x0a");
}

TEST(MergeDbCommandTest, FormatReport)
{
    const AccountRecord chequing = Account(1, "Banking", "Chequing"), savings = Account(2, "Banking", "Savings"),
                        work = Account(3, "Email", "Work mail"), ci = Account(4, "Work", "Build server"),
                        hotel = Account(5, "Travel", "Hotel rewards"), mail = Account(6, "Email", "Personal mail");
    const AccountRecord car = Account(7, "Travel", "Car rental"), netflix = Account(8, "Streaming", "Netflix");
    MergeResult result = Merge(
        {chequing, savings, work, ci, hotel, mail},
        {chequing, With(savings, FT_PASSWORD, "new"), With(work, FT_USER, "asmith"), With(ci, FT_TITLE, "CI server"),
         hotel, mail, car},
        {With(chequing, FT_PASSWORD, "new"), With(savings, FT_PASSWORD, "new"), With(work, FT_NOTES, "VPN"), ci,
         mail, netflix});
    ASSERT_TRUE(result.conflicts.empty());
    EXPECT_EQ(MergeDbCommand::FormatReport(result, FILES),
              "Merged accounts.dat (base), laptop.dat (lhs), and phone.dat (rhs)\n"
              "into merged.dat: 7 accounts\n"
              "\n"
              "Added\n"
              "  + Streaming/Netflix     rhs\n"
              "  + Travel/Car rental     lhs\n"
              "Changed\n"
              "  ~ Banking/Chequing      Password (rhs)\n"
              "  ~ Banking/Savings       Password (lhs, rhs, same change)\n"
              "  ~ Email/Work mail       User (lhs), Notes (rhs)\n"
              "  ~ Work/CI server        Title (lhs, was Build server)\n"
              "Deleted\n"
              "  - Travel/Hotel rewards  rhs\n"
              "Unchanged from base\n"
              "    1 account\n");
    EXPECT_EQ(MergeDbCommand::FormatWarnings(result, FILES), "");
}

TEST(MergeDbCommandTest, FormatReportLeavesOutEmptySections)
{
    const AccountRecord a = Account(1, "", "Router"), b = Account(2, "Banking", "Savings");
    MergeResult result = Merge({a, b}, {a}, {a, b});
    EXPECT_EQ(MergeDbCommand::FormatReport(result, FILES),
              "Merged accounts.dat (base), laptop.dat (lhs), and phone.dat (rhs)\n"
              "into merged.dat: 1 account\n"
              "\n"
              "Deleted\n"
              "  - Banking/Savings  lhs\n"
              "Unchanged from base\n"
              "    1 account\n");
}

TEST(MergeDbCommandTest, FormatReportWithDbPassword)
{
    const AccountRecord a = Account(1, "", "Router");
    MergeResult result = Merge({a}, {a}, {With(a, FT_GROUP, "Network")});
    MergeDbPassword("base", "base", "new", result);
    EXPECT_EQ(MergeDbCommand::FormatReport(result, FILES),
              "Merged accounts.dat (base), laptop.dat (lhs), and phone.dat (rhs)\n"
              "into merged.dat: 1 account\n"
              "\n"
              "Changed\n"
              "  ~ Network/Router  Group (rhs, was empty)\n"
              "  ~ Database password (rhs)\n");
}

TEST(MergeDbCommandTest, FormatReportNoChanges)
{
    const AccountRecord a = Account(1, "", "Router"), b = Account(2, "Banking", "Savings");
    MergeResult result = Merge({a, b}, {a, b}, {b, a});
    MergeDbPassword("base", "base", "base", result);
    EXPECT_EQ(MergeDbCommand::FormatReport(result, FILES),
              "No changes: merged.dat is a copy of accounts.dat (2 accounts)\n");
}

TEST(MergeDbCommandTest, FormatConflicts)
{
    const AccountRecord chequing = Account(1, "Banking", "Chequing"), work = Account(2, "Email", "Work mail");
    const AccountRecord netflix = Account(3, "Streaming", "Netflix"), netflix2 = Account(4, "Streaming", "Netflix");
    MergeResult result = Merge(
        {chequing, work},
        {With(chequing, FT_PASSWORD, "lhs"), With(work, FT_USER, "asmith"), netflix2,
         With(netflix, FT_URL, "https://netflix.com")},
        {With(chequing, FT_PASSWORD, "rhs"), With(netflix, FT_PASSWORD, "other")});
    MergeDbPassword("base", "lhs", "rhs", result);
    ASSERT_EQ(result.conflicts.size(), 4u);

    const std::string text = MergeDbCommand::FormatConflicts(result, FILES);
    const size_t advice = text.find("\n\nTo resolve");
    ASSERT_NE(advice, std::string::npos) << text;
    EXPECT_EQ(text.substr(0, advice + 1),
              "4 conflicts, merged.dat was not written\n"
              "\n"
              "  Banking/Chequing\n"
              "    Password      changed in laptop.dat and in phone.dat, to different values\n"
              "  Email/Work mail\n"
              "    deleted in phone.dat, but changed in laptop.dat (User)\n"
              "  Streaming/Netflix (UUID " + Uuid(3) + ")\n"
              "    added in laptop.dat and in phone.dat, with different Password and URL\n"
              "  Database password\n"
              "    changed in laptop.dat and in phone.dat, to different passwords\n");

    std::string paragraph = text.substr(advice + 2);
    size_t longest = 0;
    for (size_t start = 0, end = 0; start < paragraph.size(); start = end + 1)
    {
        end = paragraph.find('\n', start);
        longest = std::max(longest, end - start);
    }
    EXPECT_LE(longest, 78u) << paragraph;
    std::replace(paragraph.begin(), paragraph.end(), '\n', ' ');
    EXPECT_EQ(paragraph,
              "To resolve a conflict, open laptop.dat or phone.dat in ncpwsafe and change the account in one of "
              "them back to what it is in accounts.dat, or to what it is in the other copy, then merge again. "
              "Change a database password with --change-password. ");
}

TEST(MergeDbCommandTest, FormatConflictsDbPasswordOnly)
{
    MergeResult result;
    MergeDbPassword("base", "lhs", "rhs", result);
    std::string text = MergeDbCommand::FormatConflicts(result, FILES);
    std::replace(text.begin(), text.end(), '\n', ' ');
    EXPECT_EQ(text,
              "1 conflict, merged.dat was not written  "
              "  Database password "
              "    changed in laptop.dat and in phone.dat, to different passwords  "
              "To resolve it, change the password of laptop.dat or phone.dat with --change-password, back to "
              "that of accounts.dat or to that of the other copy, then merge again. ");
}

TEST(MergeDbCommandTest, FormatWarnings)
{
    const AccountRecord base = Account(1, "Banking", "Chequing");
    MergeResult result = Merge({base}, {base, Account(2, "Streaming", "Netflix")},
                               {base, Account(3, "Streaming", "Netflix", "other")});
    EXPECT_EQ(MergeDbCommand::FormatWarnings(result, FILES),
              "Warning: 2 accounts are named Streaming/Netflix, added in lhs and in rhs.\n"
              "Open merged.dat and rename or delete one of them.\n");
}

TEST(MergeDbCommandTest, FormatWarningsRenamed)
{
    const AccountRecord a = Account(1, "Banking", "Chequing"), b = Account(2, "Banking", "Savings");
    MergeResult result = Merge({a, b}, {a, b, Account(3, "Banking", "Chequing")}, {a, With(b, FT_TITLE, "Chequing")});
    EXPECT_EQ(MergeDbCommand::FormatWarnings(result, FILES),
              "Warning: 3 accounts are named Banking/Chequing, in base, renamed in rhs, and added in lhs.\n"
              "Open merged.dat and rename or delete all but one of them.\n");
}
