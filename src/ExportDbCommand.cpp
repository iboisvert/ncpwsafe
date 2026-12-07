/* Copyright 2022 Ian Boisvert */
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include "PWSafeApp.h"
#include "ProgArgs.h"
#include "ExportDbCommand.h"
#include "Utils.h"

/** Export account database to plaintext */
int ExportDbCommand::Execute()
{
    assert(!output_pathname_.empty());

    AccountDb &db = app_.GetDb();

    int rc = 0;
    if (!db.ReadDb(&rc))
    {
        return rc;
    }

    // Binary, so that Windows doesn't write the line breaks in the notes as CR LF
    FILE *f = fopen(output_pathname_.c_str(), "wb");
    if (!f)
    {
        return RC_ERR_CANT_OPEN_FILE;
    }
    // Closes the file if an exception leaves early; the end of Execute() closes it itself,
    // to check the result. A deleter type rather than decltype(&fclose), whose attributes
    // (glibc's __nonnull) a template argument can't keep (-Wignored-attributes)
    struct FileCloser
    {
        void operator()(FILE *file) const { (void)fclose(file); }
    };
    std::unique_ptr<FILE, FileCloser> pf{f};

    // Header
    fprintf(f, "UUID,Group,Title,User,Password,Notes\n");
    // Records
    auto &records = db.Records();
    for (const AccountRecord &rec : records)
    {
        fprintf(f, "%s,\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"\n",
                rec.GetField(FT_UUID, ""), rec.GetField(FT_GROUP, ""), rec.GetField(FT_TITLE, ""),
                rec.GetField(FT_USER, ""), rec.GetField(FT_PASSWORD, ""), rec.GetField(FT_NOTES, ""));
    }

    // A failed fprintf() sets the stream's error flag, and fclose() writes out what is still
    // buffered, so a full disk may show only there
    bool failed = ferror(f) != 0;
    int write_errno = errno;
    if (fclose(pf.release()) != 0 && !failed)
    {
        failed = true;
        write_errno = errno;
    }
    if (failed)
    {
        // Don't leave a truncated export that looks complete. Only a regular file, though:
        // never remove a device or a pipe the user exported to
        std::error_code ec;
        if (std::filesystem::is_regular_file(output_pathname_, ec))
        {
            (void)std::filesystem::remove(output_pathname_, ec);
        }
        errno = write_errno;  // For the caller's message
        return RC_ERR_WRITE_FILE;
    }

    return RC_SUCCESS;
}
