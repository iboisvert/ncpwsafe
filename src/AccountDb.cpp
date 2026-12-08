/* Copyright 2023 Ian Boisvert */
#include "AccountDb.h"

#include <algorithm>
#include "Filesystem.h"
#include "Utils.h"

void AccountDb::Wipe()
{
    ZeroString(password_);
    records_.Wipe();
}

/** Check if file at DbPathname() exists. */
bool AccountDb::Exists() const
{
    return fs::Exists(db_pathname_);
}

bool AccountDb::ReadDb(int *rc)
{
    PwsDbRecord *records = nullptr;
    const char *pn = db_pathname_.c_str(), *pw = password_.c_str();
    bool status = pws_db_read(pn, pw, &records, rc);
    if (status)
    {
        std::unique_ptr<PwsDbRecord, decltype(&pws_free_db_records)> precords{records, pws_free_db_records};

        PwsDbRecord *prec = records;
        while (prec)
        {
            records_.Save(AccountRecord::FromPwsDbRecord(prec));
            prec = prec->next;
        }
    }
    return status;
}

bool AccountDb::ReadRecords(const std::string &pathname, const std::string &password,
                            std::vector<AccountRecord> &records, int *rc)
{
    PwsDbRecord *precords = nullptr;
    bool status = pws_db_read(pathname.c_str(), password.c_str(), &precords, rc);
    if (status)
    {
        std::unique_ptr<PwsDbRecord, decltype(&pws_free_db_records)> guard{precords, pws_free_db_records};
        // Growing the vector would copy the records (AccountRecord has no move constructor),
        // and leave the old copies unwiped
        const int count = pws_db_record_count(precords);
        records.reserve(records.size() + static_cast<size_t>(std::max(count, 0)));
        for (const PwsDbRecord *prec = precords; prec; prec = prec->next)
        {
            records.push_back(AccountRecord::FromPwsDbRecord(prec));
        }
    }
    return status;
}

PwsDbRecord *AccountDb::ConvertToPwsafeRecords()
{
    PwsDbRecord *phead = nullptr;
    for (const AccountRecord &ar : records_)
    {
        PwsDbRecord *prec = ar.ToPwsDbRecord(phead);
        if (!prec)
        {
            pws_free_db_records(phead);
            phead = nullptr;
            break;
        }
        phead = prec;
    }
    return phead;
}

bool AccountDb::WriteDb(int *rc)
{
    if (read_only_)
    {
        SetResultCode(rc, RC_ERR_READONLY);
        return false;
    }
    std::unique_ptr<PwsDbRecord, decltype(&pws_free_db_records)> precords(ConvertToPwsafeRecords(), &pws_free_db_records);
    const char *pn = db_pathname_.c_str(), *pw = password_.c_str();
    return pws_db_write(pn, pw, precords.get(), rc);
}
