/* Copyright 2020 Ian Boisvert */
#include "PWSafeApp.h"
#include "ExportDbCommand.h"
#include "ChangeDbPasswordCommand.h"
#include "GeneratePasswordCommand.h"
#include "GeneratePasswordDlg.h"
#include "GenerateTestDbCommand.h"
#include "MergeDbCommand.h"
#include "PasswordPrompt.h"
#include "ProgArgs.h"
#include "Utils.h"

#include "libpwsafe.h"
#ifdef HAVE_GLOG
#include "libglog.h"
#endif

#include <cerrno>
#include <climits>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <exception>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <getopt.h>
#include <wchar.h>
#ifdef _WIN32
#include <filesystem>
#include "Win32.h"
#else
#include <libgen.h>
#endif
#ifdef HAVE_SYS_PRCTL_H
#include <sys/prctl.h>
#endif

using std::fprintf;
using std::srand;

/** Get the program name to display from `argv[0]` */
static std::string ProgramName(char *argv0)
{
#ifdef _WIN32
    // Strip directory and `.exe` extension
    return std::filesystem::path(argv0).stem().string();
#else
    return basename(argv0);
#endif
}

/**
 * Prevent ptrace and the creation of core dumps (on Windows, opening the process
 * and crash dumps), which could expose decrypted passwords.
 * Only in Release builds, so that a debugger can attach to Debug builds.
 */
static bool DisableCoreDump()
{
#if !defined(NDEBUG)
    return true;
#elif defined(_WIN32)
    win32::DisableCrashDumps();
    if (!win32::RestrictProcessAccess())
    {
        errno = EPERM;  // For the error message
        return false;
    }
    return true;
#elif defined(HAVE_SYS_PRCTL_H)
    return prctl(PR_SET_DUMPABLE, 0) == 0;
#else
    return true;
#endif
}

static void Usage(const char *progName)
{
    using namespace std;

    // clang-format off
    fprintf(stdout,
            "Usage: %s [COMMAND] [OPTIONS] [DATABASE_FILE]\n"
            "where COMMAND is one of:\n"
            "  <default>            Open an account database\n"
#ifndef NDEBUG
            "  --test-db            Generate a test account database\n"
#endif
            "  --generate-password  Generate a list of passwords,\n"
            "                       does not change the account database\n"
            "  --export-db          Export account database as plain text\n"
            "  --change-password    Change the account database password,\n"
            "                       prompts for the new password on the terminal\n"
            "  --merge-db           Merge two edited copies of an account database\n"
            "                       with the copy they were both made from\n"
            "\n"
            "Common options:\n"
            "  -c,--config=PATHNAME Specify the configuration file\n"
            "                       Default is %s\n"
            "  DATABASE_FILE        The account database file\n"
            "  --password-file=PATHNAME\n"
            "                       Read the account database password from the first\n"
            "                       line of a file. Without it, the commands that need\n"
            "                       the password prompt for it on the terminal\n"
            "  --force              Force overwrite output file\n"
            "\n"
            "Open database options:\n"
            "  -r,--read-only       Open database as read-only\n"
            "\n"
            "Generate test database options:\n"
            "  --test-db-lang=STR   Language of strings in generated database\n"
            "                       Valid values are en-CA, ru. Default value is %s\n"
            "  --test-db-groups=N   Number of groups in the generated database\n"
            "                       Default value is %lu\n"
            "  --test-db-items=N    Number of items in the generated database\n"
            "                       Default value is %lu\n"
            "\n"
            "Generate password options:\n"
            "  --password-count=N   Generate N passwords, default count is %zd\n"
            "  --password-length=N  Length of generated passwords\n"
            "                       Default length is %zd\n"
            "  --password-policy=CHOICE\n"
            "                       where CHOICE is an index or string of value:\n"
            "                       1=%s\n"
            "                       2=%s\n"
            "                       3=%s\n"
            "                       4=%s\n"
            "                       5=%s\n"
            "                       Default CHOICE=%s\n"
            "\n"
            "Export account database options:\n"
            "  -o,--out=PATHNAME   Output file\n"
            "\n"
            "Merge account databases options:\n"
            "  --base=PATHNAME      The database both copies were made from\n"
            "  --lhs=PATHNAME       One edited copy\n"
            "  --rhs=PATHNAME       The other edited copy\n"
            "  -o,--out=PATHNAME    The merged database to write\n"
            "\n"
            "Help options:\n"
            "  -h,--help            Display this help text and exit\n"
            "  -V,--version         Display the version and exit\n",
            progName, 
            DEFAULT_CONFIG_FILE.c_str(),
            DEFAULT_GENERATE_LANGUAGE, DEFAULT_GENERATE_GROUP_COUNT, DEFAULT_GENERATE_ITEM_COUNT,
            DEFAULT_GENERATE_PASSWORD_COUNT,
            DEFAULT_PASSWORD_LENGTH,
            PasswordPolicy::GetName(static_cast<PasswordPolicy::Composition>(0)), PasswordPolicy::GetName(static_cast<PasswordPolicy::Composition>(1)), PasswordPolicy::GetName(static_cast<PasswordPolicy::Composition>(2)), PasswordPolicy::GetName(static_cast<PasswordPolicy::Composition>(3)), PasswordPolicy::GetName(static_cast<PasswordPolicy::Composition>(4)),
            PasswordPolicy::GetName(static_cast<PasswordPolicy::Composition>(DEFAULT_PASSWORD_POLICY-1))
    );
    // clang-format on
}

// NOLINTNEXTLINE(cert-dcl50-cpp)
static bool Error(const char *fmt, ...)
{
    std::va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    return false;
}

/** Check the options of `--merge-db`, see `ValidateArgs()` */
static bool ValidateMergeArgs(const InputProgArgs &args)
{
    bool result = true;
    if (args.database_)
    {
        result = Error("--merge-db takes its files with --base, --lhs, --rhs, and -o, not as %s\n",
                       args.database_->c_str());
    }

    const std::pair<const char *, const std::optional<std::string> *> files[] = {
        {"--base", &args.merge_base_},
        {"--lhs", &args.merge_lhs_},
        {"--rhs", &args.merge_rhs_},
        {"-o", &args.output_file_},
    };
    std::vector<const char *> missing;
    for (const auto &[option, value] : files)
    {
        if (!*value || (*value)->empty())
        {
            missing.push_back(option);
        }
    }
    if (!missing.empty())
    {
        // "--rhs is missing", "--lhs and --rhs are missing", "--base, --lhs, and -o are missing"
        std::string list;
        for (size_t i = 0; i < missing.size(); ++i)
        {
            if (i > 0)
            {
                list += missing.size() == 2 ? " and " : i + 1 == missing.size() ? ", and " : ", ";
            }
            list += missing[i];
        }
        return Error("--merge-db needs --base, --lhs, --rhs, and -o; %s %s missing\n", list.c_str(),
                     missing.size() == 1 ? "is" : "are");
    }

    for (const std::optional<std::string> *value : {&args.merge_base_, &args.merge_lhs_, &args.merge_rhs_})
    {
        if (!fs::Exists(**value))
        {
            result = Error("Account database file %s does not exist\n", (*value)->c_str());
        }
    }
    // Before any password is asked for: nothing is read when the merge can't be written
    if (!args.force_ && fs::Exists(*args.output_file_))
    {
        result = Error("%s exists: pass --force to overwrite it\n", args.output_file_->c_str());
    }
    return result;
}

static bool ValidateArgs(InputProgArgs &args)
{
    bool result = true;

    size_t ncmds = (args.cmd_generate_password_ ? 1 : 0)
            + (args.cmd_export_db_ ? 1 : 0) 
            + (args.cmd_generate_test_db_ ? 1 : 0) 
            + (args.cmd_change_db_password_ ? 1 : 0)
            + (args.cmd_merge_db_ ? 1 : 0);
    if (ncmds > 1)
    {
        result = Error("Only one command may be specified\n");
    }

#ifdef HAVE_GLOG
    LOG_IF(INFO, args.config_file_ && !fs::Exists(*args.config_file_)) 
        << "Configuration file \"" << *args.config_file_ << "\" does not exist";
#endif

    Operation cmd = args.GetCommand();
    if (args.database_)
    {
        if (cmd != Operation::OPEN_DB 
            && cmd != Operation::GENERATE_TEST_DB 
            && cmd != Operation::EXPORT_DB
            && cmd != Operation::CHANGE_DB_PASSWORD)
            result = false;
    }
    if (args.password_file_)
    {
        if (cmd != Operation::OPEN_DB 
            && cmd != Operation::GENERATE_TEST_DB 
            && cmd != Operation::EXPORT_DB
            && cmd != Operation::CHANGE_DB_PASSWORD
            && cmd != Operation::MERGE_DB)
            result = false;
    }
    if (args.merge_base_ || args.merge_lhs_ || args.merge_rhs_)
    {
        if (cmd != Operation::MERGE_DB)
            result = false;
    }
    if (args.read_only_)
    {
        if (cmd != Operation::OPEN_DB && cmd != Operation::GENERATE_TEST_DB)
            result = false;
    }
    if (args.generate_language_)
    {
        if (cmd != Operation::GENERATE_TEST_DB)
            result = false;
        else
        {
            if (args.generate_language_->compare("en-CA") != 0 && args.generate_language_->compare("ru") != 0)
                result = Error("Valid languages for test database are: en-CA, ru\n");
        }
    }
    if (args.generate_group_count_)
    {
        if (cmd != Operation::GENERATE_TEST_DB)
            result = false;
        else
        {
            if (*args.generate_group_count_ < 1)
            {
                result = Error("Test account database group count must be > 0\n");
            }
        }
    }
    if (args.generate_item_count_)
    {
        if (cmd != Operation::GENERATE_TEST_DB)
            result = false;
        else
        {
            if (*args.generate_item_count_ < 1)
            {
                result = Error("Test account database item count must be > 0\n");
            }
        }
    }
    if (args.generate_password_count_)
    {
        if (cmd != Operation::GENERATE_PASSWORD)
            result = false;
        else
        {
            if (*args.generate_password_count_ < 1)
            {
                result = Error("Generated password count must be > 0\n");
            }
        }
    }
    if (args.password_policy_)
    {
        if (cmd != Operation::GENERATE_PASSWORD)
            result = false;
        else
        {
            if (*args.password_policy_ < 1 || *args.password_policy_ > PasswordPolicy::COMPOSITION_COUNT)
            {
                result = Error("Invalid policy for generated passwords\n");
            }
        }
    }
    if (args.password_length_)
    {
        if (cmd != Operation::GENERATE_PASSWORD)
            result = false;
        else
        {
            if (*args.password_length_ < 1)
            {
                result = Error("Generated password length must be > 0\n");
            }
        }
    }

    if (cmd == Operation::GENERATE_TEST_DB)
    {
        if (!args.database_ || args.database_->empty())
        {
            result = Error("Account database file is required\n");
        }
        else if (!args.force_ && fs::Exists(*args.database_))
        {
            result = Error("File %s already exists\n", args.database_->c_str());
        }
    }

    if (cmd == Operation::EXPORT_DB)
    {
        if (!args.database_ || args.database_->empty())
        {
            result = Error("Account database file is required\n");
        }
        else if (!fs::Exists(*args.database_))
        {
            result = Error("Account database file %s does not exist\n", args.database_->c_str());
        }
        if (!args.output_file_ || args.output_file_->empty())
        {
            result = Error("Output file is required\n");
        }
        else if (!args.force_ && fs::Exists(*args.output_file_))
        {
            result = Error("Output file %s already exists\n", args.output_file_->c_str());
        }
    }

    if (cmd == Operation::CHANGE_DB_PASSWORD)
    {
        if (!args.database_ || args.database_->empty())
        {
            result = Error("Account database file is required\n");
        }
        else if (!fs::Exists(*args.database_))
        {
            result = Error("Account database file %s does not exist\n", args.database_->c_str());
        }
    }
    if (cmd == Operation::MERGE_DB)
    {
        result = ValidateMergeArgs(args) && result;
    }
    return result;
}

// Unscoped: getopt_long() takes the option ids as the int values of struct option, and
// returns them as ints
// NOLINTNEXTLINE(cppcoreguidelines-use-enum-class)
enum
{
    O_GENERATE_TEST_DB = 1024,
    O_TEST_DB_LANG,
    O_TEST_DB_GROUPS,
    O_TEST_DB_ITEMS,
    O_GENERATE_PASSWORD,
    O_PASSWORD_COUNT,
    O_PASSWORD_POLICY,
    O_PASSWORD_LENGTH,
    O_EXPORT_DB,
    O_CHANGE_PASSWORD,
    O_PASSWORD_FILE,
    OPT_FORCE,
    O_MERGE_DB,
    O_MERGE_BASE,
    O_MERGE_LHS,
    O_MERGE_RHS
};

// clang-format off
static constexpr struct option options[] {
    {"test-db", no_argument, nullptr, O_GENERATE_TEST_DB}, 
    {"test-db-lang", required_argument, nullptr, O_TEST_DB_LANG},
    {"test-db-groups", required_argument, nullptr, O_TEST_DB_GROUPS},
    {"test-db-items", required_argument, nullptr, O_TEST_DB_ITEMS},
    {"help", no_argument, nullptr, 'h'},
    {"version", no_argument, nullptr, 'V'},
    {"password-file", required_argument, nullptr, O_PASSWORD_FILE},
    {"read-only", no_argument, nullptr, 'r'},
    {"generate-password", no_argument, nullptr, O_GENERATE_PASSWORD},
    {"password-count", required_argument, nullptr, O_PASSWORD_COUNT},
    {"password-policy", required_argument, nullptr, O_PASSWORD_POLICY},
    {"password-length", required_argument, nullptr, O_PASSWORD_LENGTH},
    {"export-db", no_argument, nullptr, O_EXPORT_DB},
    {"out", required_argument, nullptr, 'o'},
    {"change-password", no_argument, nullptr, O_CHANGE_PASSWORD},
    {"force", no_argument, nullptr, OPT_FORCE},
    {"config", required_argument, nullptr, 'c'},
    {"merge-db", no_argument, nullptr, O_MERGE_DB},
    {"base", required_argument, nullptr, O_MERGE_BASE},
    {"lhs", required_argument, nullptr, O_MERGE_LHS},
    {"rhs", required_argument, nullptr, O_MERGE_RHS},
    {nullptr, 0, nullptr, 0},
};
// clang-format on

static bool ParseArgs(int argc, char *const argv[], InputProgArgs &args)
{
    args.prog_name_ = argv[0];

    if (argc < 2)
        return true;

    int option_index = 0;
    int c = 0;
    while ((c = getopt_long(argc, argv, "c:ho:rV", options, &option_index)) != -1)
    {
        switch (c)
        {
        case 'c': {
            assert(optarg);
            args.config_file_ = optarg;
            break;
        }
        case OPT_FORCE: {
            args.force_ = true;
            break;
        }
        case O_GENERATE_PASSWORD: {
            args.cmd_generate_password_ = true;
            break;
        }
        case O_PASSWORD_COUNT: {
            assert(optarg);
            char *pstr = optarg, *pend = nullptr;
            args.generate_password_count_ = strtoul(pstr, &pend, 10);
            break;
        }
        case O_PASSWORD_POLICY: {
            assert(optarg);
            // A 1-based policy number, or a policy name. Anything else is rejected by ValidateArgs()
            char *pstr = optarg, *pend = nullptr;
            size_t policy = strtoul(pstr, &pend, 10);
            if (pend == pstr || *pend != '\0')
            {
                policy = 0;
                for (size_t i = 0; i < PasswordPolicy::COMPOSITION_COUNT; ++i)
                {
                    const char *policyName = PasswordPolicy::GetName(static_cast<PasswordPolicy::Composition>(i));
                    if (strcmp(policyName, optarg) == 0)
                    {
                        policy = i + 1;
                        break;
                    }
                }
            }
            args.password_policy_ = policy;
            break;
        }
        case O_PASSWORD_LENGTH: {
            assert(optarg);
            args.password_length_ = strtoul(optarg, nullptr, 10);
            break;
        }
        case O_EXPORT_DB: {
            args.cmd_export_db_ = true;
            break;
        }
        case 'o': {
            assert(optarg);
            args.output_file_ = optarg;
            break;
        }
        case O_CHANGE_PASSWORD: {
            args.cmd_change_db_password_ = true;
            break;
        }
        case O_MERGE_DB: {
            args.cmd_merge_db_ = true;
            break;
        }
        case O_MERGE_BASE: {
            assert(optarg);
            args.merge_base_ = optarg;
            break;
        }
        case O_MERGE_LHS: {
            assert(optarg);
            args.merge_lhs_ = optarg;
            break;
        }
        case O_MERGE_RHS: {
            assert(optarg);
            args.merge_rhs_ = optarg;
            break;
        }
        case O_GENERATE_TEST_DB: {
            args.cmd_generate_test_db_ = true;
            break;
        }
        case O_TEST_DB_LANG: {
            assert(optarg);
            args.generate_language_ = optarg;
            break;
        }
        case O_TEST_DB_GROUPS: {
            assert(optarg);
            args.generate_group_count_ = strtoul(optarg, nullptr, 10);
            break;
        }
        case O_TEST_DB_ITEMS: {
            assert(optarg);
            args.generate_item_count_ = strtoul(optarg, nullptr, 10);
            break;
        }
        case O_PASSWORD_FILE: {
            assert(optarg);
            args.password_file_ = optarg;
            break;
        }
        case 'r': {
            args.read_only_ = true;
            break;
        }
        case 'h': {
            args.help_ = true;
            return true;
        }
        case 'V': {
            args.version_ = true;
            return true;
        }
        default:
        case '?': {
            // Unknown argument
            return false;
        }
        }
    }

    int count = argc - optind;
    if (count == 1)
    {
        const char *filename = argv[optind];
        args.database_ = filename;
    }
    else if (count > 1)
    {
        return false;
    }

    bool status = ValidateArgs(args);
    return status;
}

/**
 * Prompt for a password on the terminal, see `PromptForPassword()`. Prints why if it fails.
 * @param file_option The option that reads the password from a file instead, or `nullptr`
 */
static bool PromptPassword(const char *prompt, std::string &password, const char *file_option)
{
    switch (PromptForPassword(prompt, password))
    {
    case PasswordPromptResult::OK:
        return true;
    case PasswordPromptResult::NO_TERMINAL:
        if (file_option)
        {
            return Error("No terminal to prompt for the password on, use %s\n", file_option);
        }
        return Error("No terminal to prompt for the password on\n");
    case PasswordPromptResult::CANCELLED:
        return Error("No password was entered\n");
    case PasswordPromptResult::TOO_LONG:
        if (file_option)
        {
            return Error("The password is too long to type at the prompt, use %s\n", file_option);
        }
        return Error("The password is too long to type at the prompt\n");
    case PasswordPromptResult::FAILED:
    default:
        return Error("Unable to read the password from the terminal: %s\n", strerror(errno));
    }
}

/**
 * Prompt for a new password on the terminal, then again to confirm it.
 * @returns `false` if the passwords don't match or are empty, with `password` cleared
 */
static bool PromptNewPassword(std::string &password, const char *file_option)
{
    std::string confirm;
    bool ok = PromptPassword("New account database password: ", password, file_option)
        && PromptPassword("Confirm new password: ", confirm, file_option);
    if (ok && password != confirm)
    {
        ok = Error("The passwords do not match\n");
    }
    else if (ok && password.empty())
    {
        ok = Error("New account database password is required\n");
    }
    ZeroString(confirm);
    if (!ok)
    {
        ZeroString(password);
    }
    return ok;
}

/**
 * Set `args.password_` to the database password: from `--password-file` if it is given,
 * otherwise by prompting on the terminal for the commands that need one.
 * Opening a database without a password file prompts in the user interface instead.
 * @returns `false` if the password can't be read or is empty, after printing why
 */
static bool ReadDbPassword(InputProgArgs &args)
{
    const Operation cmd = args.GetCommand();
    std::string password;
    bool ok = true;
    if (args.password_file_)
    {
        if (!ReadPasswordFile(*args.password_file_, password))
        {
            ok = Error("Unable to read password file %s: %s\n", args.password_file_->c_str(), strerror(errno));
        }
    }
    else if (cmd == Operation::EXPORT_DB || cmd == Operation::CHANGE_DB_PASSWORD)
    {
        ok = PromptPassword("Account database password: ", password, "--password-file");
    }
    else if (cmd == Operation::GENERATE_TEST_DB)
    {
        // A new database: a mistyped password would make it unreadable
        ok = PromptNewPassword(password, "--password-file");
    }
    else
    {
        return true;
    }

    if (ok && password.empty() && cmd != Operation::OPEN_DB)
    {
        ok = Error("Account database password is required\n");
    }
    if (ok)
    {
        args.password_.emplace();
        args.password_->swap(password);
    }
    ZeroString(password);
    return ok;
}

/** Run `--change-password`, prompting for the new password once the current one is checked */
static int ChangeDbPassword(PWSafeApp &app)
{
    // Check the current password first, so that a wrong one isn't found
    // only after the new one was typed twice
    int rc = RC_SUCCESS;
    if (app.GetDb().CheckPassword(&rc))
    {
        std::string new_password;
        if (!PromptNewPassword(new_password, nullptr))
        {
            return static_cast<int>(RC_FAILURE);
        }
        rc = ChangeDbPasswordCommand{app, new_password}.Execute();
        ZeroString(new_password);
    }

    if (rc == RC_SUCCESS)
    {
        fprintf(stdout, "Account database password changed\n");
        fflush(stdout);
        return static_cast<int>(RC_SUCCESS);
    }
    if (rc == RC_ERR_INCORRECT_PASSWORD)
    {
        fprintf(stderr, "Incorrect account database password\n");
    }
    else
    {
        fprintf(stderr, "Changing account database password failed\n");
    }
    return static_cast<int>(RC_FAILURE);
}

/**
 * Leave the user interface, if it is showing, so that the terminal works again, and
 * report an exception that nothing else caught
 */
static void ReportUncaughtException(const char *what)
{
    if (stdscr != nullptr && !isendwin())
    {
        // Don't leave the last screen, which may show a password, in the terminal
        clear();
        refresh();
        endwin();
    }
    fprintf(stderr, "%s: %s\n", NCPWSAFE_APPNAME, what);
}

static int Run(int argc, char *argv[])
{
#ifdef HAVE_GLOG
    // Initialize Google’s logging library.
    google::InitGoogleLogging(argv[0]);
#endif

#ifdef _WIN32
    // UTF-8 console code pages and locale
    win32::InitConsole();
#else
    // ncurses needs a UTF-8 character set to show and edit non-ASCII account text.
    // Only LC_CTYPE, so that e.g. number formats don't change
    SetUtf8CtypeLocale();
#endif

    // Don't allow ptrace or core dumps in Release builds
    if (!DisableCoreDump())
    {
        fprintf(stderr, "Unable to disable core dumps: %s\n", strerror(errno));
        return PRC_ERR_FAIL;
    }

    InputProgArgs input_args;
    if (!ParseArgs(argc, argv, input_args))
    {
        Usage(ProgramName(argv[0]).c_str());
        return PRC_ERR_FAIL;
    }
    if (input_args.help_)
    {
        Usage(ProgramName(argv[0]).c_str());
        return 0;
    }
    if (input_args.version_)
    {
        printf("%s %s\n", NCPWSAFE_APPNAME, NCPWSAFE_VERSION);
        return 0;
    }
    if (!ReadDbPassword(input_args))
    {
        return PRC_ERR_FAIL;
    }

    PWSafeApp app;
    app.Init(ProgArgs(input_args));
    // The passwords have been copied to the app, wipe these copies
    if (input_args.password_) ZeroString(*input_args.password_);
    const ProgArgs &args = app.GetArgs();

    int result = static_cast<int>(RC_SUCCESS);
    switch (args.command_)
    {
    case Operation::OPEN_DB: 
    {
        DialogResult rc = app.Show();
        result = static_cast<int>(rc == DialogResult::OK ? RC_SUCCESS : RC_FAILURE);
        app.SavePrefs();
        if (app.SignedOff())
        {
            fprintf(stderr, "%s: signed off after %s without input\n", NCPWSAFE_APPNAME,
                    FormatDuration(app.AutoSignOffSeconds()).c_str());
            if (app.SignOffDiscardedChanges())
            {
                fprintf(stderr, "Unsaved changes were discarded.\n");
            }
            result = EXIT_AUTO_SIGN_OFF;
        }
        break;
    }
    case Operation::CHANGE_DB_PASSWORD: 
    {
        result = ChangeDbPassword(app);
        break;
    }
    case Operation::GENERATE_TEST_DB:
    {
        fprintf(stdout, "Generating test database at %s\n", args.database_.c_str());
        [[maybe_unused]] int rc = GenerateTestDbCommand{app, args.force_,
            args.generate_language_, args.generate_group_count_, args.generate_item_count_}.Execute();
        fflush(stdout);
        break;
    }
    case Operation::GENERATE_PASSWORD: 
    {
        size_t count = args.generate_password_count_;
        size_t length = args.password_length_;
        const char *policyName =
            PasswordPolicy::GetName(static_cast<PasswordPolicy::Composition>(args.password_policy_ - 1));
        fprintf(stdout, "Generating %zd password%s of length %zd using policy %s\n", count, count == 1 ? "" : "s",
                length, policyName);
        const auto passwords = GeneratePasswordCommand{app}.Execute();
        for (const auto &pw : passwords)
        {
            fprintf(stdout, "%s\n", pw.c_str());
        }
        fflush(stdout);
        break;
    }
    case Operation::MERGE_DB:
    {
        MergeDbCommand command{{args.merge_base_, args.merge_lhs_, args.merge_rhs_, args.output_file_},
                               app.GetDb().Password()};
        // The command keeps its own copy of the password from --password-file
        app.GetDb().Wipe();
        int rc = command.Execute();
        result = rc == RC_SUCCESS ? static_cast<int>(RC_SUCCESS)
                 : rc == RC_ERR_MERGE_CONFLICT ? EXIT_MERGE_CONFLICT
                                               : static_cast<int>(RC_FAILURE);
        break;
    }
    case Operation::EXPORT_DB: 
    {
        fprintf(stdout,
                "Exporting account database at %s\n"
                "Warning! The exported file will contain unencrypted passwords.\n"
                "You should securely delete the file when it is no longer needed.\n",
                args.output_file_.c_str());
        int rc = ExportDbCommand{app, args.output_file_}.Execute();
        if (rc != RC_SUCCESS)
        {
            result = static_cast<int>(RC_FAILURE);
            if (rc == RC_ERR_CANT_OPEN_FILE)
            {
                fprintf(stderr, "Error %d creating export file: %s\n", errno, strerror(errno));
            }
            else if (rc == RC_ERR_WRITE_FILE)
            {
                fprintf(stderr, "Error %d writing export file: %s\n", errno, strerror(errno));
            }
            else if (rc == RC_ERR_INCORRECT_PASSWORD)
            {
                fprintf(stderr, "An error occurred reading database file %s\n", args.database_.c_str());
            }
            else
            {
                fprintf(stderr, "An error occurred exporting the account database\n");
            }
        }
        fflush(stdout);
        break;
    }
    }

    return result;
}

int main(int argc, char *argv[])
{
    try
    {
        return Run(argc, argv);
    }
    catch (const std::exception &e)
    {
        ReportUncaughtException(e.what());
    }
    catch (...)
    {
        ReportUncaughtException("unknown error");
    }
    return PRC_ERR_FAIL;
}
