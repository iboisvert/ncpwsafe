/* Copyright 2026 Ian Boisvert */
#include "MergeDbCommand.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "config.h"
#include "ResultCode.h"
#include "Utils.h"

namespace
{

/** Columns of the merge's messages, for wrapping */
constexpr size_t TEXT_WIDTH = 78;
/** The widest the name column of the report gets: longer names push their line's details along */
constexpr int MAX_NAME_WIDTH = 40;

/** `count` and `noun`, plural unless `count` is 1, e.g. "2 accounts" */
std::string Count(size_t count, const char *noun)
{
    return std::to_string(count) + " " + noun + (count == 1 ? "" : "s");
}

/** "a", "a and b", or "a, b, and c" */
std::string JoinList(const std::vector<std::string> &items)
{
    std::string text;
    for (size_t i = 0; i < items.size(); ++i)
    {
        if (i > 0)
        {
            text += items.size() == 2 ? " and " : i + 1 == items.size() ? ", and " : ", ";
        }
        text += items[i];
    }
    return text;
}

std::string FieldNames(const std::vector<uint8_t> &fields, bool as_list)
{
    std::vector<std::string> names;
    for (uint8_t type : fields)
    {
        names.push_back(MergeDbCommand::FieldName(type));
    }
    if (as_list)
    {
        return JoinList(names);
    }
    std::string text;
    for (const std::string &name : names)
    {
        text += (text.empty() ? "" : ", ") + name;
    }
    return text;
}

/** An account's name as `GROUP/TITLE`, or `TITLE` without a group, with unprintable characters as '?' */
std::string AccountName(const std::string &group, const std::string &title)
{
    std::string name = group.empty() ? title : group + "/" + title;
    return PrintableText(name.c_str());
}

/** "lhs", "rhs", or "lhs, rhs" */
const char *SourceName(MergeSource source)
{
    switch (source)
    {
    case MergeSource::LHS:
        return "lhs";
    case MergeSource::RHS:
        return "rhs";
    case MergeSource::BOTH:
    default:
        return "lhs, rhs";
    }
}

/** The file name of a copy, as given on the command line */
const std::string &FileName(MergeSource source, const MergeFiles &files)
{
    return source == MergeSource::RHS ? files.rhs : files.lhs;
}

/** The order of the report and the conflicts: by group, then title, as in the accounts list */
template <typename T>
bool ByName(const T *a, const T *b)
{
    return std::tie(a->group, a->title, a->uuid) < std::tie(b->group, b->title, b->uuid);
}

/** The details of a changed account, e.g. "User (lhs), Title (rhs, was Build server)" */
std::string ChangedFields(const MergedAccount &account)
{
    std::string text;
    for (const MergedField &field : account.fields)
    {
        text += text.empty() ? "" : ", ";
        text += MergeDbCommand::FieldName(field.type) + " (" + SourceName(field.source);
        if (field.source == MergeSource::BOTH)
        {
            text += ", same change";
        }
        if (field.type == FT_GROUP || field.type == FT_TITLE)
        {
            text += field.was.empty() ? ", was empty" : ", was " + PrintableText(field.was.c_str());
        }
        text += ")";
    }
    return text;
}

/** How the accounts in `same` came to have its name, e.g. "added in lhs and in rhs" */
std::string Origins(const SameNameAccounts &same)
{
    using How = SameNameAccounts::Origin::How;
    std::vector<std::pair<How, std::vector<MergeSource>>> by_how;  // In the order they come
    for (const SameNameAccounts::Origin &origin : same.accounts)
    {
        auto it = std::find_if(by_how.begin(), by_how.end(), [&](const auto &entry) { return entry.first == origin.how; });
        if (it == by_how.end())
        {
            it = by_how.emplace(by_how.end(), origin.how, std::vector<MergeSource>{});
        }
        if (origin.how != How::IN_BASE
            && std::find(it->second.begin(), it->second.end(), origin.source) == it->second.end())
        {
            it->second.push_back(origin.source);
        }
    }
    std::vector<std::string> phrases;
    for (const auto &[how, sources] : by_how)
    {
        if (how == How::IN_BASE)
        {
            phrases.emplace_back("in base");
            continue;
        }
        std::string phrase = how == How::ADDED ? "added" : "renamed";
        for (size_t i = 0; i < sources.size(); ++i)
        {
            phrase += i == 0 ? " in " : " and in ";
            phrase += sources[i] == MergeSource::BOTH ? "both copies" : SourceName(sources[i]);
        }
        phrases.push_back(phrase);
    }
    return JoinList(phrases);
}

void PrintError(const std::string &message)
{
    fprintf(stderr, "%s: %s\n", NCPWSAFE_APPNAME, message.c_str());
}

/** Print why `file` couldn't be opened or read, from libpwsafe's result code */
void PrintOpenError(const std::string &file, int rc)
{
    switch (rc)
    {
    case RC_ERR_INCORRECT_PASSWORD:
        PrintError("incorrect password for " + file);
        break;
    case PRC_ERR_OPEN:
        PrintError("unable to open " + file + ": " + strerror(errno));
        break;
    case PRC_ERR_READ:
        PrintError("unable to read " + file + ": " + strerror(errno));
        break;
    case PRC_ERR_CORRUPT_DB:
    case PRC_ERR_EOF:
        PrintError(file + " is not a Password Safe database, or it is damaged");
        break;
    default:
        PrintError("an error occurred reading " + file + " (error " + std::to_string(rc) + ")");
        break;
    }
}

/** `true` if `copy` has an account of `base`, or either has none */
bool SharesAccounts(const AccountRecords &base, const AccountRecords &copy)
{
    if (base.size() == 0 || copy.size() == 0)
    {
        return true;
    }
    std::unordered_set<std::string> uuids;
    for (const AccountRecord &rec : base)
    {
        uuids.emplace(rec.GetField(FT_UUID, ""));
    }
    return std::any_of(copy.begin(), copy.end(),
                       [&](const AccountRecord &rec) { return uuids.count(rec.GetField(FT_UUID, "")) > 0; });
}

}  // namespace

MergeDbCommand::MergeDbCommand(MergeFiles files, const std::string &password, PasswordPrompt prompt)
    : files_(std::move(files)), password_(password), prompt_(std::move(prompt))
{
}

MergeDbCommand::~MergeDbCommand()
{
    Wipe();
}

void MergeDbCommand::Wipe()
{
    ZeroString(password_);
    base_.Wipe();
    lhs_.Wipe();
    rhs_.Wipe();
    out_.Wipe();
    result_.Wipe();
}

int MergeDbCommand::Execute()
{
    // Wipe on every way out, errors included
    struct Wiper
    {
        MergeDbCommand &command;
        ~Wiper() { command.Wipe(); }
    } wiper{*this};

    base_.DbPathname() = files_.base;
    lhs_.DbPathname() = files_.lhs;
    rhs_.DbPathname() = files_.rhs;
    if (!FindPassword(base_, /*is_copy*/ false) || !Read(base_)
        || !FindPassword(lhs_, /*is_copy*/ true) || !Read(lhs_)
        || !FindPassword(rhs_, /*is_copy*/ true) || !Read(rhs_))
    {
        return RC_FAILURE;
    }
    for (const AccountDb *copy : {&lhs_, &rhs_})
    {
        if (!SharesAccounts(base_.Records(), copy->Records()))
        {
            PrintError(copy->DbPathname() + " has no account in common with " + files_.base
                       + ", so it doesn't look like a copy of it. Check the file names: two unrelated"
                         " databases would merge into every account of both");
            return RC_FAILURE;
        }
    }

    result_ = Merge(base_.Records(), lhs_.Records(), rhs_.Records());
    std::string password = MergeDbPassword(base_.Password(), lhs_.Password(), rhs_.Password(), result_);
    out_.Password().swap(password);
    ZeroString(password);
    if (!result_.conflicts.empty())
    {
        fprintf(stderr, "%s: %s", NCPWSAFE_APPNAME, FormatConflicts(result_, files_).c_str());
        return RC_ERR_MERGE_CONFLICT;
    }

    const std::string report = FormatReport(result_, files_);
    const std::string warnings = FormatWarnings(result_, files_);
    out_.DbPathname() = files_.out;
    out_.Records() = std::move(result_.records);
    // pws_db_write() writes a temporary file, which replaces the output only once it is
    // complete, so the output can be one of the inputs
    int rc = RC_SUCCESS;
    if (!out_.WriteDb(&rc))
    {
        if (rc == PRC_ERR_OPEN || rc == PRC_ERR_WRITE)
        {
            PrintError("unable to write " + files_.out + ": " + strerror(errno));
        }
        else
        {
            PrintError("an error occurred writing " + files_.out + " (error " + std::to_string(rc) + ")");
        }
        return RC_FAILURE;
    }

    fputs(report.c_str(), stdout);
    fflush(stdout);
    fputs(warnings.c_str(), stderr);
    return RC_SUCCESS;
}

bool MergeDbCommand::FindPassword(AccountDb &db, bool is_copy)
{
    const std::string &file = db.DbPathname();

    // The passwords known so far: a copy usually has base's password
    std::vector<const std::string *> known;
    for (const std::string *password : {&password_, &base_.Password(), &lhs_.Password()})
    {
        if (!password->empty() && std::none_of(known.begin(), known.end(), [&](const std::string *p) { return *p == *password; }))
        {
            known.push_back(password);
        }
    }
    for (const std::string *password : known)
    {
        int rc = RC_SUCCESS;
        if (db.CheckPassword(*password, &rc))
        {
            db.Password() = *password;
            return true;
        }
        if (rc != RC_ERR_INCORRECT_PASSWORD)
        {
            PrintOpenError(file, rc);
            return false;
        }
    }
    if (!known.empty() && !is_copy)
    {
        // The password file's password doesn't open base: it is the one to fix
        PrintOpenError(file, RC_ERR_INCORRECT_PASSWORD);
        return false;
    }

    std::string password;
    const std::string prompt = "Password for " + file + ": ";
    switch (prompt_(prompt.c_str(), password))
    {
    case PasswordPromptResult::OK:
        break;
    case PasswordPromptResult::NO_TERMINAL:
        if (known.empty())
        {
            fprintf(stderr, "No terminal to prompt for the password on, use --password-file\n");
        }
        else
        {
            PrintError("the password of --password-file doesn't open " + file
                       + ", and there is no terminal to prompt for its password on");
        }
        return false;
    case PasswordPromptResult::CANCELLED:
        fprintf(stderr, "No password was entered\n");
        return false;
    case PasswordPromptResult::TOO_LONG:
        fprintf(stderr, "The password is too long to type at the prompt, use --password-file\n");
        return false;
    case PasswordPromptResult::FAILED:
    default:
        fprintf(stderr, "Unable to read the password from the terminal: %s\n", strerror(errno));
        return false;
    }

    bool ok = false;
    int rc = RC_SUCCESS;
    if (password.empty())
    {
        fprintf(stderr, "Account database password is required\n");
    }
    else if (!db.CheckPassword(password, &rc))
    {
        PrintOpenError(file, rc);
    }
    else
    {
        db.Password().swap(password);
        ok = true;
    }
    ZeroString(password);
    return ok;
}

bool MergeDbCommand::Read(AccountDb &db)
{
    std::vector<AccountRecord> records;
    int rc = RC_SUCCESS;
    bool ok = AccountDb::ReadRecords(db.DbPathname(), db.Password(), records, &rc);
    if (!ok)
    {
        PrintOpenError(db.DbPathname(), rc);
    }
    else if (std::string problem = CheckRecords(records, db.DbPathname()); !problem.empty())
    {
        PrintError(problem);
        ok = false;
    }
    if (ok)
    {
        // In the file's order: the merged database keeps base's
        db.Records() = AccountRecords(std::move(records));
    }
    for (AccountRecord &rec : records)
    {
        rec.Wipe();
    }
    return ok;
}

std::string MergeDbCommand::CheckRecords(const std::vector<AccountRecord> &records, const std::string &file)
{
    std::unordered_map<std::string, const AccountRecord *> by_uuid;
    for (const AccountRecord &rec : records)
    {
        const std::string uuid = rec.GetField(FT_UUID, "");
        if (uuid.empty())
        {
            return file + " has accounts without a UUID, as Password Safe V1 databases do, and merging"
                          " matches accounts by their UUIDs. Merging needs copies of one V2 database: open the"
                          " original in ncpwsafe and save it with ^S, which converts it to V2, then make the"
                          " copies from it";
        }
        auto [it, inserted] = by_uuid.emplace(uuid, &rec);
        if (!inserted)
        {
            const AccountRecord &other = *it->second;
            return file + " has two accounts with the UUID " + uuid + ": "
                   + AccountName(other.GetField(FT_GROUP, ""), other.GetField(FT_TITLE, "")) + " and "
                   + AccountName(rec.GetField(FT_GROUP, ""), rec.GetField(FT_TITLE, ""));
        }
    }
    return "";
}

std::string MergeDbCommand::FieldName(uint8_t type)
{
    switch (type)
    {
    case FT_GROUP:
        return "Group";
    case FT_TITLE:
        return "Title";
    case FT_USER:
        return "User";
    case FT_PASSWORD:
        return "Password";
    case FT_URL:
        return "URL";
    case FT_EMAIL:
        return "Email";
    case FT_NOTES:
        return "Notes";
    default:
    {
        char name[16] = {};
        snprintf(name, sizeof(name), "Field 0x%02x", static_cast<unsigned>(type));
        return name;
    }
    }
}

std::string MergeDbCommand::FormatReport(const MergeResult &result, const MergeFiles &files)
{
    const std::string total = Count(result.records.size(), "account");
    if (result.accounts.empty() && !result.password_source)
    {
        return "No changes: " + files.out + " is a copy of " + files.base + " (" + total + ")\n";
    }

    std::vector<const MergedAccount *> accounts;
    for (const MergedAccount &account : result.accounts)
    {
        accounts.push_back(&account);
    }
    std::sort(accounts.begin(), accounts.end(), ByName<MergedAccount>);
    int width = 0;
    for (const MergedAccount *account : accounts)
    {
        width = std::max(width, std::min(DisplayWidth(AccountName(account->group, account->title)), MAX_NAME_WIDTH));
    }

    std::string report = "Merged " + files.base + " (base), " + files.lhs + " (lhs), and " + files.rhs + " (rhs)\n"
                         + "into " + files.out + ": " + total + "\n\n";
    const std::pair<MergedAccount::Change, const char *> sections[] = {
        {MergedAccount::Change::ADDED, "Added"},
        {MergedAccount::Change::CHANGED, "Changed"},
        {MergedAccount::Change::DELETED, "Deleted"},
    };
    for (const auto &[change, heading] : sections)
    {
        const bool password_changed = change == MergedAccount::Change::CHANGED && result.password_source;
        const bool any = std::any_of(accounts.begin(), accounts.end(),
                                     [c = change](const MergedAccount *account) { return account->change == c; });
        if (!any && !password_changed)
        {
            continue;
        }
        report += std::string(heading) + "\n";
        const char mark = change == MergedAccount::Change::ADDED ? '+' : change == MergedAccount::Change::CHANGED ? '~' : '-';
        for (const MergedAccount *account : accounts)
        {
            if (account->change != change)
            {
                continue;
            }
            const std::string name = AccountName(account->group, account->title);
            const int padding = std::max(width - DisplayWidth(name), 0) + 2;
            report += std::string("  ") + mark + " " + name + std::string(static_cast<size_t>(padding), ' ')
                      + (change == MergedAccount::Change::CHANGED ? ChangedFields(*account) : SourceName(account->source))
                      + "\n";
        }
        if (password_changed)
        {
            report += std::string("  ~ Database password (") + SourceName(*result.password_source) + ")\n";
        }
    }
    if (result.unchanged > 0)
    {
        report += "Unchanged from base\n    " + Count(result.unchanged, "account") + "\n";
    }
    return report;
}

std::string MergeDbCommand::FormatConflicts(const MergeResult &result, const MergeFiles &files)
{
    std::vector<const MergeConflict *> conflicts;
    const MergeConflict *password_conflict = nullptr;
    for (const MergeConflict &conflict : result.conflicts)
    {
        if (conflict.kind == MergeConflict::Kind::DB_PASSWORD)
        {
            password_conflict = &conflict;
        }
        else
        {
            conflicts.push_back(&conflict);
        }
    }
    std::sort(conflicts.begin(), conflicts.end(), ByName<MergeConflict>);
    if (password_conflict)
    {
        conflicts.push_back(password_conflict);  // Last
    }

    const std::string in_both = "in " + files.lhs + " and in " + files.rhs;
    std::string text = Count(result.ConflictCount(), "conflict") + ", " + files.out + " was not written\n\n";
    for (const MergeConflict *conflict : conflicts)
    {
        switch (conflict->kind)
        {
        case MergeConflict::Kind::FIELDS:
        case MergeConflict::Kind::DELETED_AND_CHANGED:
        case MergeConflict::Kind::ADDED_DIFFERENT:
            text += "  " + AccountName(conflict->group, conflict->title)
                    + (conflict->show_uuid ? " (UUID " + conflict->uuid + ")" : "") + "\n";
            break;
        case MergeConflict::Kind::DB_PASSWORD:
            text += "  Database password\n";
            break;
        }
        switch (conflict->kind)
        {
        case MergeConflict::Kind::FIELDS:
            for (uint8_t type : conflict->fields)
            {
                std::string name = FieldName(type);
                name.resize(std::max(name.size() + 2, size_t{14}), ' ');
                text += "    " + name + "changed " + in_both + ", to different values\n";
            }
            break;
        case MergeConflict::Kind::DELETED_AND_CHANGED:
        {
            const MergeSource changed_in = conflict->deleted_in == MergeSource::LHS ? MergeSource::RHS : MergeSource::LHS;
            text += "    deleted in " + FileName(conflict->deleted_in, files) + ", but changed in "
                    + FileName(changed_in, files) + " (" + FieldNames(conflict->fields, false) + ")\n";
            break;
        }
        case MergeConflict::Kind::ADDED_DIFFERENT:
            text += "    added " + in_both + ", with different " + FieldNames(conflict->fields, true) + "\n";
            break;
        case MergeConflict::Kind::DB_PASSWORD:
            text += "    changed " + in_both + ", to different passwords\n";
            break;
        }
    }

    std::string advice;
    if (conflicts.size() > (password_conflict ? 1 : 0))
    {
        advice = "To resolve a conflict, open " + files.lhs + " or " + files.rhs
                 + " in ncpwsafe and change the account in one of them back to what it is in " + files.base
                 + ", or to what it is in the other copy, then merge again.";
        if (password_conflict)
        {
            advice += " Change a database password with --change-password.";
        }
    }
    else
    {
        advice = "To resolve it, change the password of " + files.lhs + " or " + files.rhs
                 + " with --change-password, back to that of " + files.base
                 + " or to that of the other copy, then merge again.";
    }
    text += "\n";
    for (const std::string &line : WrapText(advice, TEXT_WIDTH))
    {
        text += line + "\n";
    }
    return text;
}

std::string MergeDbCommand::FormatWarnings(const MergeResult &result, const MergeFiles &files)
{
    if (result.same_names.empty())
    {
        return "";
    }
    std::string text;
    for (const SameNameAccounts &same : result.same_names)
    {
        text += "Warning: " + std::to_string(same.accounts.size()) + " accounts are named "
                + AccountName(same.group, same.title) + ", " + Origins(same) + ".\n";
    }
    const char *which = result.same_names.size() > 1         ? "all but one account of each name"
                        : result.same_names[0].accounts.size() > 2 ? "all but one of them"
                                                                   : "one of them";
    text += "Open " + files.out + " and rename or delete " + which + ".\n";
    return text;
}
