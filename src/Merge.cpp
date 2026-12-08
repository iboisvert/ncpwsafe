/* Copyright 2026 Ian Boisvert */
#include "Merge.h"

#include <algorithm>
#include <initializer_list>
#include <map>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace
{

using UuidIndex = std::unordered_map<std::string, const AccountRecord *>;

std::string Uuid(const AccountRecord &rec)
{
    return rec.GetField(FT_UUID, "");
}

UuidIndex IndexByUuid(const AccountRecords &records)
{
    UuidIndex index;
    for (const AccountRecord &rec : records)
    {
        index.emplace(Uuid(rec), &rec);
    }
    return index;
}

const AccountRecord *Find(const UuidIndex &index, const std::string &uuid)
{
    auto it = index.find(uuid);
    return it == index.end() ? nullptr : it->second;
}

/**
 * A field's value, a missing field being the same as an empty one.
 * The view ends at the end of a NUL-terminated string, so `data()` can be given to `SetField()`.
 */
std::string_view Value(const AccountRecord &rec, uint8_t type)
{
    return rec.GetField(type, "");
}

/** The fields in the order the account details dialog shows them, then the others by type */
int FieldRank(uint8_t type)
{
    static constexpr uint8_t ORDER[] = {FT_GROUP, FT_TITLE, FT_USER, FT_PASSWORD, FT_URL, FT_EMAIL, FT_NOTES};
    const auto *it = std::find(std::begin(ORDER), std::end(ORDER), type);
    return it != std::end(ORDER) ? static_cast<int>(it - std::begin(ORDER)) : 0x100 + type;
}

bool FieldOrder(uint8_t a, uint8_t b)
{
    return FieldRank(a) < FieldRank(b);
}

/** The field types of the records, other than the UUID, in `FieldOrder()` */
std::vector<uint8_t> FieldTypes(std::initializer_list<const AccountRecord *> records)
{
    std::vector<uint8_t> types;
    for (const AccountRecord *rec : records)
    {
        for (const auto &field : rec->Fields())
        {
            if (field.first != FT_UUID && std::find(types.begin(), types.end(), field.first) == types.end())
            {
                types.push_back(field.first);
            }
        }
    }
    std::sort(types.begin(), types.end(), FieldOrder);
    return types;
}

/** The fields whose values differ between `a` and `b`, in `FieldOrder()` */
std::vector<uint8_t> DifferentFields(const AccountRecord &a, const AccountRecord &b)
{
    std::vector<uint8_t> fields;
    for (uint8_t type : FieldTypes({&a, &b}))
    {
        if (Value(a, type) != Value(b, type))
        {
            fields.push_back(type);
        }
    }
    return fields;
}

/** Number of records named `group`/`title` */
size_t CountNamed(const AccountRecords &records, std::string_view group, std::string_view title)
{
    return static_cast<size_t>(std::count_if(records.begin(), records.end(), [&](const AccountRecord &rec) {
        return Value(rec, FT_GROUP) == group && Value(rec, FT_TITLE) == title;
    }));
}

class Merger
{
    const AccountRecords &base_, &lhs_, &rhs_;
    UuidIndex base_index_, lhs_index_, rhs_index_;
    MergeResult result_;
    std::vector<AccountRecord> records_;
    /** How each of `records_` came to have its name */
    std::vector<SameNameAccounts::Origin> origins_;

public:
    Merger(const AccountRecords &base, const AccountRecords &lhs, const AccountRecords &rhs)
        : base_(base), lhs_(lhs), rhs_(rhs), base_index_(IndexByUuid(base)), lhs_index_(IndexByUuid(lhs)),
          rhs_index_(IndexByUuid(rhs))
    {
        // Growing the vector would copy the records (AccountRecord has no move constructor, #47),
        // and leave the old copies unwiped
        records_.reserve(base.size() + lhs.size() + rhs.size());
    }

    MergeResult Run()
    {
        for (const AccountRecord &b : base_)
        {
            const std::string uuid = Uuid(b);
            const AccountRecord *l = Find(lhs_index_, uuid);
            const AccountRecord *r = Find(rhs_index_, uuid);
            if (l && r)
            {
                MergeFields(b, *l, *r);
            }
            else if (l)
            {
                DeletedIn(MergeSource::RHS, b, *l);
            }
            else if (r)
            {
                DeletedIn(MergeSource::LHS, b, *r);
            }
            else
            {
                AddChange(MergedAccount::Change::DELETED, MergeSource::BOTH, b);
            }
        }
        for (const AccountRecord &l : lhs_)
        {
            const std::string uuid = Uuid(l);
            if (Find(base_index_, uuid))
            {
                continue;
            }
            if (const AccountRecord *r = Find(rhs_index_, uuid))
            {
                AddedInBoth(l, *r);
            }
            else
            {
                Add(l, MergeSource::LHS);
            }
        }
        for (const AccountRecord &r : rhs_)
        {
            const std::string uuid = Uuid(r);
            if (!Find(base_index_, uuid) && !Find(lhs_index_, uuid))
            {
                Add(r, MergeSource::RHS);
            }
        }

        FindSameNames();
        result_.records = AccountRecords(std::move(records_));
        return std::move(result_);
    }

private:
    MergedAccount &AddChange(MergedAccount::Change change, MergeSource source, const AccountRecord &rec)
    {
        return result_.accounts.emplace_back(MergedAccount{
            change, source, std::string(Value(rec, FT_GROUP)), std::string(Value(rec, FT_TITLE)), Uuid(rec), {}});
    }

    MergeConflict &AddConflict(MergeConflict::Kind kind, const AccountRecord &rec, const AccountRecords &file)
    {
        const std::string_view group = Value(rec, FT_GROUP), title = Value(rec, FT_TITLE);
        MergeConflict conflict{};
        conflict.kind = kind;
        conflict.group = group;
        conflict.title = title;
        conflict.uuid = Uuid(rec);
        conflict.show_uuid = CountNamed(file, group, title) > 1;
        return result_.conflicts.emplace_back(std::move(conflict));
    }

    void Add(const AccountRecord &rec, MergeSource source)
    {
        AddChange(MergedAccount::Change::ADDED, source, rec);
        records_.push_back(rec);
        origins_.push_back({SameNameAccounts::Origin::How::ADDED, source});
    }

    /** An account of base that is in both copies */
    void MergeFields(const AccountRecord &b, const AccountRecord &l, const AccountRecord &r)
    {
        AccountRecord merged;
        merged.SetField(FT_UUID, Uuid(b).c_str());
        std::vector<MergedField> changes;
        std::vector<uint8_t> conflicting;
        for (uint8_t type : FieldTypes({&b, &l, &r}))
        {
            const std::string_view bv = Value(b, type), lv = Value(l, type), rv = Value(r, type);
            const bool lhs_changed = lv != bv, rhs_changed = rv != bv;
            std::string_view value = bv;
            if (lhs_changed && rhs_changed && lv != rv)
            {
                conflicting.push_back(type);
                continue;
            }
            if (lhs_changed || rhs_changed)
            {
                const MergeSource source = !rhs_changed ? MergeSource::LHS
                                           : !lhs_changed ? MergeSource::RHS
                                                          : MergeSource::BOTH;
                value = lhs_changed ? lv : rv;
                const bool is_name = type == FT_GROUP || type == FT_TITLE;
                changes.push_back({type, source, is_name ? std::string(bv) : std::string()});
            }
            merged.SetField(type, value.data());
        }

        if (!conflicting.empty())
        {
            AddConflict(MergeConflict::Kind::FIELDS, b, base_).fields = std::move(conflicting);
            merged.Wipe();
            return;
        }
        SameNameAccounts::Origin origin{SameNameAccounts::Origin::How::IN_BASE, MergeSource::BOTH};
        if (changes.empty())
        {
            ++result_.unchanged;
        }
        else
        {
            AddChange(MergedAccount::Change::CHANGED, MergeSource::BOTH, merged).fields = changes;
            for (const MergedField &field : changes)
            {
                if (field.type != FT_GROUP && field.type != FT_TITLE)
                {
                    continue;
                }
                // The group from one copy and the title from the other: both renamed it
                const bool renamed = origin.how == SameNameAccounts::Origin::How::RENAMED;
                origin = {SameNameAccounts::Origin::How::RENAMED,
                          renamed && origin.source != field.source ? MergeSource::BOTH : field.source};
            }
        }
        // Swapped in, not copied: AccountRecord has no move constructor (#47)
        records_.emplace_back();
        swap(records_.back(), merged);
        origins_.push_back(origin);
    }

    /** An account of base that one copy deleted, and `kept`, the other copy, has */
    void DeletedIn(MergeSource deleted_in, const AccountRecord &b, const AccountRecord &kept)
    {
        std::vector<uint8_t> changed = DifferentFields(b, kept);
        if (changed.empty())
        {
            AddChange(MergedAccount::Change::DELETED, deleted_in, b);
        }
        else
        {
            MergeConflict &conflict = AddConflict(MergeConflict::Kind::DELETED_AND_CHANGED, b, base_);
            conflict.deleted_in = deleted_in;
            conflict.fields = std::move(changed);
        }
    }

    /** An account that isn't in base, and that both copies added */
    void AddedInBoth(const AccountRecord &l, const AccountRecord &r)
    {
        std::vector<uint8_t> different = DifferentFields(l, r);
        if (different.empty())
        {
            Add(l, MergeSource::BOTH);
        }
        else
        {
            AddConflict(MergeConflict::Kind::ADDED_DIFFERENT, l, lhs_).fields = std::move(different);
        }
    }

    /** The names that several accounts have after the merge, at least one of which didn't have it in base */
    void FindSameNames()
    {
        using Name = std::pair<std::string_view, std::string_view>;
        std::map<Name, std::vector<size_t>> named;  // The indexes in records_ of the accounts with each name
        std::vector<Name> order;
        for (size_t i = 0; i < records_.size(); ++i)
        {
            Name name{Value(records_[i], FT_GROUP), Value(records_[i], FT_TITLE)};
            auto &indexes = named[name];
            if (indexes.empty())
            {
                order.push_back(name);
            }
            indexes.push_back(i);
        }
        for (const Name &name : order)
        {
            const std::vector<size_t> &indexes = named[name];
            const bool new_to_name = std::any_of(indexes.begin(), indexes.end(), [&](size_t i) {
                return origins_[i].how != SameNameAccounts::Origin::How::IN_BASE;
            });
            if (indexes.size() < 2 || !new_to_name)
            {
                continue;
            }
            SameNameAccounts same{std::string(name.first), std::string(name.second), {}};
            for (size_t i : indexes)
            {
                same.accounts.push_back(origins_[i]);
            }
            result_.same_names.push_back(std::move(same));
        }
    }
};

}  // namespace

size_t MergeResult::ConflictCount() const
{
    size_t count = 0;
    for (const MergeConflict &conflict : conflicts)
    {
        count += conflict.kind == MergeConflict::Kind::FIELDS ? conflict.fields.size() : 1;
    }
    return count;
}

MergeResult Merge(const AccountRecords &base, const AccountRecords &lhs, const AccountRecords &rhs)
{
    return Merger(base, lhs, rhs).Run();
}

std::string MergeDbPassword(const std::string &base, const std::string &lhs, const std::string &rhs,
                            MergeResult &result)
{
    const bool lhs_changed = lhs != base, rhs_changed = rhs != base;
    if (lhs_changed && rhs_changed && lhs != rhs)
    {
        result.conflicts.emplace_back().kind = MergeConflict::Kind::DB_PASSWORD;
        return base;
    }
    if (!lhs_changed && !rhs_changed)
    {
        return base;
    }
    result.password_source = !rhs_changed ? MergeSource::LHS : !lhs_changed ? MergeSource::RHS : MergeSource::BOTH;
    return lhs_changed ? lhs : rhs;
}
