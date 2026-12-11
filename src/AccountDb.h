/* Copyright 2023 Ian Boisvert */
#ifndef HAVE_ACCOUNTDB_H
#define HAVE_ACCOUNTDB_H

#include <memory>
#include <vector>
#include <string>
#include <cassert>

#include "libpwsafe.h"

#include "AccountRecords.h"
#include "Filesystem.h"
#include "ResultCode.h"


struct AccountDb
{
    AccountDb() = default;
    AccountDb(const AccountDb &) = default;
    AccountDb(AccountDb &&) = default;
    AccountDb &operator=(const AccountDb &) = default;
    AccountDb &operator=(AccountDb &&) = default;
    /** Wipes the password and the records, also when an exception unwinds past it (#53) */
    ~AccountDb()
    {
        Wipe();
    }

    /** Pathname of database file */
    std::string &DbPathname()
    {
        return db_pathname_;
    }
    /** Pathname of database file */
    const std::string &DbPathname() const
    {
        return db_pathname_;
    }

    /** Database password */
    std::string &Password()
    {
        return password_;
    }

    /** Database read-only flag, default `false` */
    bool &ReadOnly()
    {
        return read_only_;
    }
    /** Database read-only flag, default `false` */
    const bool &ReadOnly() const
    {
        return read_only_;
    }

    /** Check if file at DbPathname() exists. */
    bool Exists() const;

    /** Returns `true` if the collection or elements of the collection have been modified */
    bool IsDirty() const
    {
        return records_.IsDirty();
    }
    /** Resets the dirty state to `false` */
    void ClearDirty() const
    {
        records_.ClearDirty();
    }
    
    /** Database account records collection. */
    AccountRecords &Records()
    {
        return records_;
    }
    /** Database account records collection. */
    const AccountRecords &Records() const
    {
        return records_;
    }

    /** Check that `password` is correct for account database at DbPathname(). */
    bool CheckPassword(const std::string &password, int *rc = nullptr) const
    {
        const char *pn = db_pathname_.c_str(), *pw = password.c_str();
        return pws_db_check_password(pn, pw, rc);
    }
    /** Check that Password() is correct for account database at DbPathname(). */
    bool CheckPassword(int *rc = nullptr) const
    {
        return CheckPassword(password_, rc);
    }

    /**
     * Overwrite the password and every record's fields with zeros, and remove the records.
     * The pathname and read-only flag are kept.
     */
    void Wipe();

    /** Read the account database at DbPathname() using Password() */
    bool ReadDb(int *rc = nullptr);

    /**
     * Read the records of the account database at `pathname` as they are in the file:
     * in the file's order, without giving a UUID to a record that has none, and keeping
     * records that have the same UUID. Records() is unchanged.
     * WriteDb() writes the records in the order of Records(), so they read back in that order.
     * The records are appended to `records`.
     */
    static bool ReadRecords(const std::string &pathname, const std::string &password,
                            std::vector<AccountRecord> &records, int *rc = nullptr);

    /**
     * Calls pws_db_write() to write the database records to 
     * the file at DbPathname().
     * \returns `RC_ERR_READONLY` if ReadOnly() is `true`, and `PRC_ERR_ALLOC` if the
     *   records couldn't be converted for libpwsafe; the file is then left as it was
    */
    bool WriteDb(int *rc = nullptr);

private:
    std::string db_pathname_;
    std::string password_;
    bool read_only_ = false;
    AccountRecords records_;

    /** 
     * Convert the database records to pwsafe records 
     * Caller is responsible to free records by calling
     * `pws_free_db_records()`
     * \returns `nullptr` if there are no records, or if a record couldn't be converted
     */
    PwsDbRecord *ConvertToPwsafeRecords();

#ifdef FRIEND_TEST
    FRIEND_TEST(AccountDbTest, TestConvertToPwsafeSucceeds);
    FRIEND_TEST(AccountDbTest, FailedConversionWritesNothing);
#endif
};

#endif