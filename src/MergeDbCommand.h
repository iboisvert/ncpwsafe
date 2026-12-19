/* Copyright 2026 Ian Boisvert */
#ifndef HAVE_MERGEDBCOMMAND_H
#define HAVE_MERGEDBCOMMAND_H

#include <functional>
#include <string>
#include <vector>

#include "AccountDb.h"
#include "Merge.h"
#include "PasswordPrompt.h"

/** The files of `--merge-db`, as they were given on the command line */
struct MergeFiles
{
    std::string base;
    std::string lhs;
    std::string rhs;
    std::string out;
};

/**
 * Merge two edited copies of an account database with the copy they were made from,
 * and write the result, for `--merge-db`. See `Merge()`.
 */
class MergeDbCommand
{
public:
    /** Prompts for a password on the terminal, see `PromptForPassword()` */
    using PasswordPrompt = std::function<PasswordPromptResult(const char *prompt, std::string &password)>;

    /**
     * @param password The password from `--password-file`, tried on every file, or empty
     *        to prompt for base's password. The command keeps a copy, zeroed when it is destroyed.
     * @param prompt Prompts for a password that isn't known
     */
    MergeDbCommand(MergeFiles files, const std::string &password, PasswordPrompt prompt = PromptForPassword);
    ~MergeDbCommand();
    MergeDbCommand(const MergeDbCommand &) = delete;
    MergeDbCommand &operator=(const MergeDbCommand &) = delete;

    /**
     * Read the three databases, merge them, and write the output, unless there is a conflict
     * or another error. Prints the report on standard output, and errors and warnings on
     * standard error. Every database is wiped from memory before returning.
     * @returns `RC_SUCCESS`, `RC_ERR_MERGE_CONFLICT`, or `RC_FAILURE` for any other error
     */
    int Execute();

    /** The report of a merge without conflicts, for standard output */
    static std::string FormatReport(const MergeResult &result, const MergeFiles &files);
    /**
     * The conflicts of a merge, for standard error, after "ncpwsafe: ".
     * Names the copies by their file names.
     */
    static std::string FormatConflicts(const MergeResult &result, const MergeFiles &files);
    /** Warnings about the merged database, for standard error, or empty */
    static std::string FormatWarnings(const MergeResult &result, const MergeFiles &files);
    /** A field's name, as the account details dialog shows it, e.g. "Password" */
    static std::string FieldName(uint8_t type);
    /**
     * Check that every record of `file` has a UUID, and that no two have the same one.
     * @returns Why the records can't be merged, or empty
     */
    static std::string CheckRecords(const std::vector<AccountRecord> &records, const std::string &file);

private:
    MergeFiles files_;
    std::string password_;
    PasswordPrompt prompt_;
    AccountDb base_, lhs_, rhs_, out_;
    MergeResult result_;

    /** Find the password of `db`, as `--merge-db` in the man page says. Prints why if it fails */
    bool FindPassword(AccountDb &db, bool is_copy);
    /** Read `db` with its password, and check its records. Prints why if it fails */
    bool Read(AccountDb &db);
    /** Wipe every database and the merge result from memory */
    void Wipe();
};

#endif  // #ifndef HAVE_MERGEDBCOMMAND_H
