/* Copyright 2023 Ian Boisvert */
#include "AccountDb.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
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
        // AccountRecord has no move constructor (#47): growing the vector, or pushing a
        // temporary, would copy records and leave the old copies unwiped. So reserve, and
        // swap each record in
        const int count = pws_db_record_count(precords);
        const size_t first = records.size();
        records.reserve(first + static_cast<size_t>(std::max(count, 0)));
        for (const PwsDbRecord *prec = precords; prec; prec = prec->next)
        {
            AccountRecord rec = AccountRecord::FromPwsDbRecord(prec);
            records.emplace_back();
            swap(records.back(), rec);
        }
        // libpwsafe lists the records last to first
        std::reverse(records.begin() + static_cast<std::ptrdiff_t>(first), records.end());
    }
    return status;
}

PwsDbRecord *AccountDb::ConvertToPwsafeRecords()
{
    PwsDbRecord *phead = nullptr;
    // Each record goes at the head of the list: add them last to first, so that the list,
    // and the file, has them in the order of the collection
    const auto rend = std::make_reverse_iterator(records_.begin());
    for (auto it = std::make_reverse_iterator(records_.end()); it != rend; ++it)
    {
        PwsDbRecord *prec = it->ToPwsDbRecord(phead);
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
    if (!precords && records_.size() > 0)
    {
        // pws_db_write() would write an empty database for the null list (#49)
        SetResultCode(rc, PRC_ERR_ALLOC);
        return false;
    }
    const char *pn = db_pathname_.c_str(), *pw = password_.c_str();
    return pws_db_write(pn, pw, precords.get(), rc);
}
