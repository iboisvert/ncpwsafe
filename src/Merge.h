/* Copyright 2026 Ian Boisvert */
#ifndef HAVE_MERGE_H
#define HAVE_MERGE_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "AccountRecords.h"

/**
 * Three-way merge of account databases, for `--merge-db`: two copies of a database,
 * lhs and rhs, edited apart, with base, the copy they were both made from.
 * Accounts are matched by UUID, and merged field by field. No I/O.
 */

/** Where a change in the merged database came from */
enum class MergeSource
{
    LHS,
    RHS,
    BOTH,  ///< lhs and rhs made the same change
};

/** A field that the merge took from a copy, because it changed there */
struct MergedField
{
    uint8_t type = 0;
    MergeSource source = MergeSource::LHS;
    /** Base's value, for the group and title only: the other fields can hold secrets */
    std::string was;
};

/** An account that the merge added, changed or deleted */
struct MergedAccount
{
    enum class Change
    {
        ADDED,
        CHANGED,
        DELETED,
    };
    Change change = Change::ADDED;
    MergeSource source = MergeSource::LHS;  ///< The copy that added or deleted it (CHANGED: see `fields`)
    std::string group;  ///< In the merged database, or in base for a deleted account
    std::string title;
    std::string uuid;
    std::vector<MergedField> fields;  ///< The fields that changed, CHANGED only
};

/** A change that the merge can't make, because lhs and rhs disagree */
struct MergeConflict
{
    enum class Kind
    {
        FIELDS,               ///< `fields` changed in lhs and in rhs, to different values
        DELETED_AND_CHANGED,  ///< Deleted in `deleted_in`, but the other copy changed `fields`
        ADDED_DIFFERENT,      ///< Added in lhs and in rhs, with different `fields`
        DB_PASSWORD,          ///< The database password changed in lhs and in rhs, to different passwords
    };
    Kind kind = Kind::FIELDS;
    std::string group;  ///< In base, or in lhs when the account isn't in base
    std::string title;
    std::string uuid;
    /** The group and title aren't unique in the file they come from, so show the UUID */
    bool show_uuid = false;
    MergeSource deleted_in = MergeSource::LHS;  ///< DELETED_AND_CHANGED only
    std::vector<uint8_t> fields;
};

/** Accounts that have the same group and title in the merged database, but not in base */
struct SameNameAccounts
{
    /** How one of the accounts came to have the name */
    struct Origin
    {
        enum class How
        {
            IN_BASE,  ///< It has the name in base
            ADDED,    ///< Added in `source`
            RENAMED,  ///< Its group or title changed in `source`
        };
        How how = How::IN_BASE;
        MergeSource source = MergeSource::BOTH;
    };
    std::string group;
    std::string title;
    std::vector<Origin> accounts;
};

struct MergeResult
{
    /**
     * The merged records: base's accounts in base's order, then the accounts
     * added in lhs, then those added in rhs, each in its file's order.
     * Not complete when there are conflicts.
     */
    AccountRecords records;
    /** The accounts added, changed and deleted, in no particular order */
    std::vector<MergedAccount> accounts;
    /** Number of accounts left as they are in base */
    size_t unchanged = 0;
    std::vector<MergeConflict> conflicts;
    std::vector<SameNameAccounts> same_names;
    /** Set when the database password changed, see `MergeDbPassword()` */
    std::optional<MergeSource> password_source;

    /** Number of conflicts, counting each field of a `FIELDS` conflict */
    size_t ConflictCount() const;

    /** Overwrite the merged records' fields with zeros, and remove them */
    void Wipe()
    {
        records.Wipe();
    }
};

/**
 * Merge `lhs` and `rhs`, two edited copies of `base`. See `--merge-db` in the man page for the rules.
 * Every account must have a UUID, and a UUID can't be used twice in one file.
 * The result's records share no storage with the inputs.
 */
MergeResult Merge(const AccountRecords &base, const AccountRecords &lhs, const AccountRecords &rhs);

/**
 * Merge the database password as one more field: base's, unless a copy changed it.
 * Sets `result.password_source`, or adds a conflict when both copies changed it
 * to different passwords.
 * @returns The merged password (base's when there's a conflict). The caller zeroes it.
 */
std::string MergeDbPassword(const std::string &base, const std::string &lhs, const std::string &rhs,
                            MergeResult &result);

#endif  // #ifndef HAVE_MERGE_H
