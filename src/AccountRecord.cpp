/* Copyright 2023 Ian Boisvert */
#include "AccountRecord.h"
#include "libicu.h"
#include "Utils.h"

AccountRecord::~AccountRecord()
{
    for (auto &field : fields_)
    {
        ZeroString(field.second);
    }
}

AccountRecord &AccountRecord::operator=(const AccountRecord &src)
{
    if (fields_ != src.fields_)
    {
        AccountRecord copy{src};
        swap(*this, copy);  // The copy's destructor zeroes the old fields
        dirty_ = true;
    }
    return *this;
}

AccountRecord &AccountRecord::operator=(AccountRecord &&src) noexcept
{
    if (fields_ != src.fields_)
    {
        swap(*this, src);  // `src`'s destructor zeroes the old fields
        dirty_ = true;
    }
    return *this;
}

void AccountRecord::SetField(uint8_t field_type, const char *value)
{
    auto it = fields_.find(field_type);
    if (it != fields_.end())
    {
        // Assigning a shorter value would leave the end of the old one in the buffer
        ZeroString(it->second);
    }
    if (value && *value)
    {
        if (it != fields_.end())
        {
            it->second = value;
        }
        else
        {
            fields_.emplace(field_type, value);
        }
        dirty_ = true;
    }
    else if (it != fields_.end())
    {
        fields_.erase(it);
    }
}

void AccountRecord::Wipe()
{
    for (auto &field : fields_)
    {
        ZeroString(field.second);
    }
    fields_.clear();
    dirty_ = false;
}

AccountRecord AccountRecord::FromPwsDbRecord(const PwsDbRecord *prec)
{
    assert(prec);

    // Every field, not only those ncpwsafe shows: WriteDb() writes back what the record
    // holds, so a field left out here would be dropped from the file when it is saved (#48).
    // libpwsafe lists the fields last to first; where a type is there twice, keep the one
    // pws_rec_get_field() returns, the first in the list
    AccountRecord rec;
    for (const PwsDbField *field = prec->fields; field; field = field->next)
    {
        if (field->type != FT_END && field->value && *field->value)
        {
            rec.fields_.emplace(field->type, field->value);
        }
    }
    rec.dirty_ = !rec.fields_.empty();
    return rec;
}

PwsDbRecord *AccountRecord::ToPwsDbRecord(PwsDbRecord *phead) const
{
    PwsDbRecord *prec = pws_add_record(phead);
    if (prec)
    {
        for (auto &entry : fields_)
        {
            const PwsFieldType field_type = (PwsFieldType)entry.first;
            const char *value = entry.second.c_str();
            if (!pws_add_field(prec, field_type, value))
            {
                // A record without one of its fields would be written without it (#49):
                // free this record only, and leave the list as it was
                prec->next = nullptr;
                pws_free_db_records(prec);
                return nullptr;
            }
        }
    }
    return prec;
}

/** 
 * Returns `true` if the field exists and if the 
 * field value contains substring `substr`.
 * Substring is matched using case-insensitive comparison.
 */
bool AccountRecord::FieldContainsCaseInsensitive(uint8_t field_type, const std::string &substr) const
{
    const char *field = GetField(field_type);
    if (field)
    {
        // Case fold both strings, so the query matches whatever the case of either
        icu::UnicodeString val = icu::UnicodeString::fromUTF8(field);
        icu::UnicodeString sub = icu::UnicodeString::fromUTF8(substr);
        if (val.foldCase().indexOf(sub.foldCase()) != -1)
        {
            return true;
        }
    }
    return false;
}

/**
 * Compare a field in two account records.
 * 
 * \returns
 *   If either record does not contain field `field_type`, returns `false`.
 *   If both records contain field `field_type` and values are equal, return `true`,
 *     otherwise returns `false`.
*/
bool FieldCompare(uint8_t field_type, const AccountRecord &a, const AccountRecord &b)
{
    const char *fa = a.GetField(field_type);
    const char *fb = b.GetField(field_type);
    if (!fa || !fb)
    {
        return false;
    }

    return icu::UnicodeString::fromUTF8(fa) == icu::UnicodeString::fromUTF8(fb);
}
