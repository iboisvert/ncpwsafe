/* Copyright 2023 Ian Boisvert */
#include <string>
#include <filesystem>
#include <memory>
#include <vector>
#include <gtest/gtest.h>
#include "libpwsafe.h"
#include "AccountDb.h"
#include "FreedMemoryWatch.h"

TEST(AccountDbTest, TestConvertToPwsafeSucceeds)
{
    // Define UUID field or it will be added automagically
    AccountRecords records{
        {{FT_GROUP, "grp1"}, {FT_TITLE, "acct1"}, {FT_UUID, "uuid1"}},
        {{FT_GROUP, "grp1"}, {FT_TITLE, "acct2"}, {FT_UUID, "uuid2"}},
        {{FT_GROUP, "grp2"}, {FT_TITLE, "acct3"}, {FT_UUID, "uuid3"}},
    };

    AccountDb db;
    db.records_ = records;

    std::unique_ptr<PwsDbRecord, decltype(&pws_free_db_records)> precords_pwsafe(db.ConvertToPwsafeRecords(), &pws_free_db_records);
    // Count records and fields
    size_t nrec = 0, nfields = 0;
    PwsDbRecord *prec = precords_pwsafe.get();
    while (prec)
    {
        ++nrec;
        PwsDbField *pfield = prec->fields;
        while (pfield)
        {
            ++nfields;
            pfield = pfield->next;
        }
        prec = prec->next;
    }

    ASSERT_EQ(3, nrec);
    ASSERT_EQ(9, nfields);
}

TEST(AccountDbTest, RecordsReadBackInTheOrderWritten)
{
    // Not sorted: --merge-db writes base's accounts, then the added ones
    const std::vector<std::string> titles{"Zed", "Alpha", "Mid"};
    AccountDb db;
    db.DbPathname() = (std::filesystem::temp_directory_path() / "ncpwsafe-order-test.dat").string();
    db.Password() = "password";
    std::vector<AccountRecord> records;
    for (size_t i = 0; i < titles.size(); ++i)
    {
        records.push_back(AccountRecord{{FT_UUID, std::string(31, '0') + std::to_string(i + 1)},
                                        {FT_TITLE, titles[i]}});
    }
    db.Records() = AccountRecords(records);
    int rc = 0;
    ASSERT_TRUE(db.WriteDb(&rc)) << rc;

    std::vector<AccountRecord> read;
    ASSERT_TRUE(AccountDb::ReadRecords(db.DbPathname(), db.Password(), read, &rc)) << rc;
    std::vector<std::string> read_titles;
    for (const AccountRecord &rec : read)
    {
        read_titles.emplace_back(rec.GetField(FT_TITLE, ""));
    }
    EXPECT_EQ(read_titles, titles);

    // And in that order in the file, which libpwsafe lists last to first
    PwsDbRecord *precords = nullptr;
    ASSERT_TRUE(pws_db_read(db.DbPathname().c_str(), "password", &precords, &rc)) << rc;
    std::unique_ptr<PwsDbRecord, decltype(&pws_free_db_records)> guard{precords, pws_free_db_records};
    std::vector<std::string> list_titles;
    for (const PwsDbRecord *prec = precords; prec; prec = prec->next)
    {
        list_titles.emplace_back(pws_rec_get_field(prec, FT_TITLE));
    }
    EXPECT_EQ(list_titles, (std::vector<std::string>{"Mid", "Alpha", "Zed"}));

    std::error_code ec;
    std::filesystem::remove(db.DbPathname(), ec);
}

TEST(AccountDbTest, FieldsNcpwsafeDoesNotKnowSurviveAReadAndAWrite)
{
    // #48: a field that another Password Safe client wrote, and that ncpwsafe doesn't show,
    // was dropped from the file when the database was saved
    constexpr auto FT_CTIME = static_cast<PwsFieldType>(0x07);
    constexpr auto FT_POLICY = static_cast<PwsFieldType>(0x0b);
    const std::string pathname = (std::filesystem::temp_directory_path() / "ncpwsafe-fields-test.dat").string();
    int rc = 0;
    {
        std::unique_ptr<PwsDbRecord, decltype(&pws_free_db_records)> prec{pws_new_record(), pws_free_db_records};
        ASSERT_TRUE(prec);
        ASSERT_TRUE(pws_add_field(prec.get(), FT_UUID, "0123456789ABCDEF0123456789ABCDEF"));
        ASSERT_TRUE(pws_add_field(prec.get(), FT_TITLE, "Chequing"));
        ASSERT_TRUE(pws_add_field(prec.get(), FT_CTIME, "\x01\x02\x03\x04"));
        ASSERT_TRUE(pws_add_field(prec.get(), FT_POLICY, "policy"));
        ASSERT_TRUE(pws_db_write(pathname.c_str(), "password", prec.get(), &rc)) << rc;
    }

    AccountDb db;
    db.DbPathname() = pathname;
    db.Password() = "password";
    ASSERT_TRUE(db.ReadDb(&rc)) << rc;
    ASSERT_TRUE(db.WriteDb(&rc)) << rc;

    PwsDbRecord *precords = nullptr;
    ASSERT_TRUE(pws_db_read(pathname.c_str(), "password", &precords, &rc)) << rc;
    std::unique_ptr<PwsDbRecord, decltype(&pws_free_db_records)> guard{precords, pws_free_db_records};
    ASSERT_TRUE(precords);
    EXPECT_STREQ(pws_rec_get_field(precords, FT_TITLE), "Chequing");
    EXPECT_STREQ(pws_rec_get_field(precords, FT_CTIME), "\x01\x02\x03\x04");
    EXPECT_STREQ(pws_rec_get_field(precords, FT_POLICY), "policy");

    std::error_code ec;
    std::filesystem::remove(pathname, ec);
}

TEST(AccountDbTest, FailedConversionWritesNothing)
{
    // #49: when a record couldn't be converted for libpwsafe, WriteDb() passed the null list
    // to pws_db_write(), which wrote an empty database, and reported success.
    // pws_add_field() fails for a field of type FT_END, as it does when it can't allocate
    AccountDb db;
    db.DbPathname() = (std::filesystem::temp_directory_path() / "ncpwsafe-convert-test.dat").string();
    db.Password() = "password";
    db.Records() = AccountRecords{{{FT_UUID, "00000000000000000000000000000001"}, {FT_TITLE, "Kept"}}};
    int rc = 0;
    ASSERT_TRUE(db.WriteDb(&rc)) << rc;

    db.Records() = AccountRecords{
        {{FT_UUID, "00000000000000000000000000000001"}, {FT_TITLE, "Kept"}},
        {{FT_UUID, "00000000000000000000000000000002"}, {FT_TITLE, "Bad"}, {FT_END, "x"}},
    };
    EXPECT_EQ(db.ConvertToPwsafeRecords(), nullptr);
    rc = 0;
    EXPECT_FALSE(db.WriteDb(&rc));
    EXPECT_EQ(rc, PRC_ERR_ALLOC);

    // The file is as it was
    std::vector<AccountRecord> read;
    ASSERT_TRUE(AccountDb::ReadRecords(db.DbPathname(), db.Password(), read, &rc)) << rc;
    ASSERT_EQ(read.size(), 1U);
    EXPECT_STREQ(read[0].GetField(FT_TITLE), "Kept");

    std::error_code ec;
    std::filesystem::remove(db.DbPathname(), ec);
}

TEST(AccountDbTest, EmptyDatabaseIsWritten)
{
    // No records is not a failed conversion
    AccountDb db;
    db.DbPathname() = (std::filesystem::temp_directory_path() / "ncpwsafe-empty-test.dat").string();
    db.Password() = "password";
    int rc = 0;
    EXPECT_TRUE(db.WriteDb(&rc)) << rc;
    std::vector<AccountRecord> read;
    ASSERT_TRUE(AccountDb::ReadRecords(db.DbPathname(), db.Password(), read, &rc)) << rc;
    EXPECT_TRUE(read.empty());

    std::error_code ec;
    std::filesystem::remove(db.DbPathname(), ec);
}

TEST(AccountDbTest, ReadingLeavesNoCopiesOfTheRecords)
{
    // #47: reading a database copied each record as the collection grew and was sorted,
    // and freed the copies without zeroing them
    constexpr const char *SECRET = "pw-47-a-password-that-is-on-the-heap";
    AccountDb db;
    db.DbPathname() = (std::filesystem::temp_directory_path() / "ncpwsafe-copies-test.dat").string();
    db.Password() = "password";
    {
        std::vector<AccountRecord> records;
        for (int i = 0; i < 40; ++i)
        {
            // Not in order, so that reading sorts them
            const std::string n = std::to_string(100 + (i * 17) % 40);
            AccountRecord rec;
            rec.SetField(FT_UUID, (std::string(29, '0') + n).c_str());
            rec.SetField(FT_TITLE, n.c_str());
            rec.SetField(FT_PASSWORD, SECRET);
            records.push_back(std::move(rec));
        }
        db.Records() = AccountRecords(std::move(records));
    }
    int rc = 0;
    ASSERT_TRUE(db.WriteDb(&rc)) << rc;
    db.Wipe();
    db.Password() = "password";

    {
        FreedMemoryWatch watch(SECRET);
        ASSERT_TRUE(db.ReadDb(&rc)) << rc;
        EXPECT_EQ(db.Records().size(), 40U);
        db.Wipe();
        EXPECT_FALSE(watch.Found());
    }

    std::error_code ec;
    std::filesystem::remove(db.DbPathname(), ec);
}

TEST(AccountDbTest, DestroyedDatabaseIsWiped)
{
    // #53: an exception that unwound past the database freed its password as it was
    constexpr const char *SECRET = "pw-53-a-password-that-is-on-the-heap";
    FreedMemoryWatch watch(SECRET);
    {
        AccountDb db;
        db.Password() = SECRET;
        AccountRecord rec;
        rec.SetField(FT_TITLE, "Chequing");
        rec.SetField(FT_PASSWORD, SECRET);
        db.Records().Save(rec);
        rec.Wipe();
    }
    EXPECT_FALSE(watch.Found());
}
