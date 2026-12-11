/* Copyright 2026 Ian Boisvert */
#include <memory>
#include <string>
#include <type_traits>
#include <vector>
#include <gtest/gtest.h>
#include "AccountRecord.h"
#include "AccountRecords.h"
#include "FreedMemoryWatch.h"

namespace
{
// Field types that ncpwsafe doesn't show: the creation time and the password policy
constexpr auto FT_CTIME = static_cast<PwsFieldType>(0x07);
constexpr auto FT_POLICY = static_cast<PwsFieldType>(0x0b);
}

TEST(AccountRecordTest, FromPwsDbRecordKeepsEveryField)
{
    // #48: only the fields ncpwsafe shows were copied, so saving dropped the others
    std::unique_ptr<PwsDbRecord, decltype(&pws_free_db_records)> prec{pws_new_record(), pws_free_db_records};
    ASSERT_TRUE(prec);
    ASSERT_TRUE(pws_add_field(prec.get(), FT_TITLE, "Chequing"));
    ASSERT_TRUE(pws_add_field(prec.get(), FT_PASSWORD, "pw"));
    ASSERT_TRUE(pws_add_field(prec.get(), FT_CTIME, "\x01\x02\x03\x04"));
    ASSERT_TRUE(pws_add_field(prec.get(), FT_POLICY, "policy"));

    const AccountRecord rec = AccountRecord::FromPwsDbRecord(prec.get());
    EXPECT_STREQ(rec.GetField(FT_TITLE), "Chequing");
    EXPECT_STREQ(rec.GetField(FT_PASSWORD), "pw");
    EXPECT_STREQ(rec.GetField(FT_CTIME), "\x01\x02\x03\x04");
    EXPECT_STREQ(rec.GetField(FT_POLICY), "policy");
    EXPECT_EQ(rec.Fields().size(), 4U);

    // And back
    std::unique_ptr<PwsDbRecord, decltype(&pws_free_db_records)> back{rec.ToPwsDbRecord(nullptr), pws_free_db_records};
    ASSERT_TRUE(back);
    EXPECT_STREQ(pws_rec_get_field(back.get(), FT_CTIME), "\x01\x02\x03\x04");
    EXPECT_STREQ(pws_rec_get_field(back.get(), FT_POLICY), "policy");
}

TEST(AccountRecordTest, FromPwsDbRecordKeepsTheFieldLibpwsafeReturns)
{
    // A type that is there twice: the value pws_rec_get_field() returns, as before
    std::unique_ptr<PwsDbRecord, decltype(&pws_free_db_records)> prec{pws_new_record(), pws_free_db_records};
    ASSERT_TRUE(prec);
    ASSERT_TRUE(pws_add_field(prec.get(), FT_TITLE, "first"));
    ASSERT_TRUE(pws_add_field(prec.get(), FT_TITLE, "second"));
    const AccountRecord rec = AccountRecord::FromPwsDbRecord(prec.get());
    EXPECT_STREQ(rec.GetField(FT_TITLE), pws_rec_get_field(prec.get(), FT_TITLE));
}

TEST(AccountRecordTest, FieldContainsCaseInsensitive)
{
    const AccountRecord rec{{FT_TITLE, "Bookstore"}, {FT_NOTES, "VPN required"}};
    EXPECT_TRUE(rec.FieldContainsCaseInsensitive(FT_TITLE, "book"));
    EXPECT_TRUE(rec.FieldContainsCaseInsensitive(FT_TITLE, "Book"));
    EXPECT_TRUE(rec.FieldContainsCaseInsensitive(FT_TITLE, "BOOK"));
    EXPECT_TRUE(rec.FieldContainsCaseInsensitive(FT_TITLE, "kSt"));
    EXPECT_TRUE(rec.FieldContainsCaseInsensitive(FT_NOTES, "vpn"));
    EXPECT_FALSE(rec.FieldContainsCaseInsensitive(FT_TITLE, "bookshop"));
    // The field isn't set
    EXPECT_FALSE(rec.FieldContainsCaseInsensitive(FT_USER, "book"));
}

TEST(AccountRecordTest, FieldContainsCaseInsensitiveNonAscii)
{
    const AccountRecord rec{{FT_TITLE, "Сберегательный счёт"}, {FT_USER, "Crème brûlée"}};
    EXPECT_TRUE(rec.FieldContainsCaseInsensitive(FT_TITLE, "сбер"));
    EXPECT_TRUE(rec.FieldContainsCaseInsensitive(FT_TITLE, "СЧЁТ"));
    EXPECT_TRUE(rec.FieldContainsCaseInsensitive(FT_USER, "BRÛLÉE"));
    EXPECT_FALSE(rec.FieldContainsCaseInsensitive(FT_USER, "brulee"));
    EXPECT_FALSE(rec.FieldContainsCaseInsensitive(FT_TITLE, "счет"));
}

// #47: copies of records were freed without being zeroed. Longer than a short string, so
// that it is on the heap
constexpr const char *SECRET = "pw-47-a-password-that-is-on-the-heap";

// A growing vector moves its records only if moving can't throw; otherwise it copies them
static_assert(std::is_nothrow_move_constructible_v<AccountRecord>);
static_assert(std::is_nothrow_move_assignable_v<AccountRecord>);

TEST(AccountRecordTest, FreedMemoryWatchFindsAnUnzeroedCopy)
{
    // The check the tests below rely on
    FreedMemoryWatch watch(SECRET);
    {
        const std::string copy(SECRET);
    }
    EXPECT_TRUE(watch.Found());
}

TEST(AccountRecordTest, DestroyedRecordIsZeroed)
{
    FreedMemoryWatch watch(SECRET);
    {
        AccountRecord rec;
        rec.SetField(FT_PASSWORD, SECRET);
        AccountRecord copy{rec};
        AccountRecord moved{std::move(copy)};
    }
    EXPECT_FALSE(watch.Found());
}

TEST(AccountRecordTest, AssignedOverRecordIsZeroed)
{
    FreedMemoryWatch watch(SECRET);
    {
        AccountRecord rec;
        rec.SetField(FT_PASSWORD, SECRET);
        AccountRecord other;
        other.SetField(FT_PASSWORD, "other");
        rec = other;
        AccountRecord third;
        third.SetField(FT_PASSWORD, SECRET);
        rec = std::move(third);
        rec = AccountRecord{};
    }
    EXPECT_FALSE(watch.Found());
}

TEST(AccountRecordTest, SetFieldZeroesTheOldValue)
{
    FreedMemoryWatch watch(SECRET);
    {
        AccountRecord rec;
        rec.SetField(FT_PASSWORD, SECRET);
        rec.SetField(FT_PASSWORD, "short");
        EXPECT_STREQ(rec.GetField(FT_PASSWORD), "short");
        rec.SetField(FT_NOTES, SECRET);
        rec.SetField(FT_NOTES, nullptr);
        EXPECT_EQ(rec.GetField(FT_NOTES), nullptr);
    }
    EXPECT_FALSE(watch.Found());
}

TEST(AccountRecordTest, GrowingVectorLeavesNoCopies)
{
    FreedMemoryWatch watch(SECRET);
    {
        std::vector<AccountRecord> records;
        for (int i = 0; i < 100; ++i)
        {
            records.emplace_back();
            records.back().SetField(FT_PASSWORD, SECRET);
        }
    }
    EXPECT_FALSE(watch.Found());
}

TEST(AccountRecordTest, SavingRecordsLeavesNoCopies)
{
    // What AccountDb::ReadDb() does for each record of the file
    FreedMemoryWatch watch(SECRET);
    {
        AccountRecords records;
        for (int i = 0; i < 50; ++i)
        {
            const std::string uuid = std::to_string(1000 + 37 * (i % 7) + i);
            AccountRecord rec;
            rec.SetField(FT_UUID, uuid.c_str());
            rec.SetField(FT_TITLE, uuid.c_str());
            rec.SetField(FT_PASSWORD, SECRET);
            records.Save(rec);
            // And again, which updates it
            records.Save(rec);
        }
        records.Wipe();
    }
    EXPECT_FALSE(watch.Found());
}

TEST(AccountRecordTest, MovedAssignmentMarksChange)
{
    AccountRecord rec{{FT_TITLE, "a"}};
    EXPECT_FALSE(rec.IsDirty());
    rec = AccountRecord{{FT_TITLE, "a"}};
    EXPECT_FALSE(rec.IsDirty());
    rec = AccountRecord{{FT_TITLE, "b"}};
    EXPECT_TRUE(rec.IsDirty());
    EXPECT_STREQ(rec.GetField(FT_TITLE), "b");
}
