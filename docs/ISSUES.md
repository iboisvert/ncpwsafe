# Issues

Known open issues. Severity is one of:

- **Critical**: a bug that loses or corrupts account data, or exposes secrets.
- **Important**: a bug that breaks the build, the tests or a security guarantee, or that gets in the way of normal use.
- **Minor**: a smaller defect, a portability difference or a project-convention violation.

## 1. A comment or section in the preferences file aborts Debug builds

**Severity:** Important

`IniHandler()` in `src/Prefs.cpp` handles every node that libconfini dispatches, and asserts that
it is a key:

```cpp
assert(dispatch->type == IniNodeType::INI_KEY);
```

libconfini also dispatches comments, sections and other nodes. So a preferences file with a comment
or a section, such as

```ini
# a comment
backup-count = 2

[theme]
heading = bold
```

aborts a Debug build at startup (`Assertion 'dispatch->type == IniNodeType::INI_KEY' failed`, exit
134), even for `--generate-password`. A Release build doesn't abort, but stores every node's text as
a key and value, so comments and section names become preferences, and the TUI writes them back as
keys when it exits (`Prefs::WritePrefs()` writes the whole map).

The README already suggests editing the file by hand (`theme = mono`), and the planned templates
(`docs/dev-plan.md` §1.4) live in sections of this file.

**Fix:** take only `INI_KEY` nodes, and use the node's section (`append_to`) to tell top-level keys
from keys in sections. Add a unit test that reads a file with comments, blank lines and sections.

## 2. An empty new database password is asked about, then rejected

**Severity:** Minor

In the Change Account Database Password dialog (`^C` in the accounts list), an empty new password
asks `Password is empty. Are you sure?`. Answering `y` closes the dialog, but
`ChangeDbPasswordCommand::Write()` returns `RC_ERR_INVALID_ARG` for an empty password, so the user
gets `An error occurred changing the account database password.` and the password isn't changed.
`--change-password` rejects an empty password too.

**Fix:** decide whether an empty database password is allowed. If it is, accept it in `Write()`
(keeping `--change-password`'s check if wanted); if not, reject it in the dialog's validation
instead of asking. Add a TUI test for the answer.

## 3. `--export-db` reports success when writing the file fails

**Severity:** Important

`ExportDbCommand::Execute()` in `src/ExportDbCommand.cpp` checks only that `fopen()` succeeds. It
ignores the results of `fprintf()` and of the `fclose()` that flushes the file, and returns
`RC_SUCCESS`. When the disk is full, or the file is on a network file system that fails on close,
`--export-db` exits 0 and leaves a truncated export, which the user may keep as their only copy.

**Fix:** close the file explicitly at the end, check `ferror()` and the result of `fclose()`, and
return an error (and remove the partial file) when either fails. A CLI test can export to
`/dev/full` on Linux.

## 4. Database backups bypass the injected `Filesystem`, so the tests can't check them

**Severity:** Minor

`PWSafeApp` takes a `Filesystem` so tests can mock it, but database backups only partly go
through it:

- `PWSafeApp::CleanBackups()` in `src/PWSafeApp.cpp` checks each backup recorded in the
  preferences (`backup.0`, `backup.1`, ...) with `std::filesystem::status()` directly, and drops
  the ones that aren't regular files. `Filesystem` has no `Status()` to mock.
- `PWSafeApp::BackupDbImpl()` calls `Canonical(path, ec)`, but `FilesystemMock` in
  `test/PWSafeApp-tests.cpp` overrides only `Canonical(path)`, so the tests run the real
  `std::filesystem::canonical()` on the made-up backup path. It fails, and returns an empty path.

So in `AppTest.TestBackupDb_DstDoesntExist` and `TestBackupDb_DstDoesExist`, `BackupDb()` records
an empty pathname as `backup.0`, then `CleanBackups()` finds no such file and deletes the key
again. The tests can check the copy, but not which backups end up in the preferences, nor the
rotation that `backup-count` controls.

The same code has a small bug of its own: when `Canonical(backup, ec)` fails, `BackupDbImpl()`
assigns its empty result to `backup` (the comment says `// Ignore errors`), so it records an empty
pathname instead of the uncanonicalized one. The next `CleanBackups()` then forgets that backup,
and it is never rotated out.

**Fix:** add `Status()` (or an `IsRegularFile()`) to `Filesystem` and use it in `CleanBackups()`,
override `Canonical(path, ec)` in `FilesystemMock`, and keep the original path when canonicalizing
fails. Then add unit tests that the backups are recorded in the injected `Prefs` and that
`backup-count` removes the oldest.

## 9. Text in a legacy code page is taken as UTF-8

**Severity:** Important

(Numbered 9 because the `win-tui` branch adds #5 to #8.)

ncpwsafe takes every field of a V1/V2 database as UTF-8: `AccountDb::ReadDb()` keeps libpwsafe's
bytes as they are, and the TUI, search and the exports all treat them as UTF-8. But nothing in a
V1/V2 file says how its text is encoded, and files written by other programs can hold another
encoding. Password Safe 3.x for Windows writes V1/V2 text in the system's ANSI code page
(`CP_ACP`: Windows-1252, 1251, 932 and so on, by country), and on Linux and macOS in the locale's
encoding. See "Text encoding of V1/V2 files" in `dev-plan.md` §5.8.

For a field like that, with any character outside ASCII in it:

- The TUI shows it garbled, and `DisplayWidth()` counts each byte that isn't valid UTF-8 as a
  column, so the accounts list's columns can be off.
- Search can't find it: `icu::UnicodeString::fromUTF8()` in `AccountRecord.cpp` turns the bytes
  into U+FFFD.
- Editing it in a dialog may change bytes the user didn't touch, because the form library is given
  text that isn't valid in the UTF-8 locale. For a password, the saved password would then no longer
  be the one the user had. Not checked yet.
- `--export-db` writes the bytes unchanged, so the export isn't valid UTF-8, and a spreadsheet or
  script reading it as UTF-8 garbles the field.

No file of ncpwsafe's own has this problem: it writes UTF-8. Only databases written by other
programs, with non-ASCII text in them, do. The reverse also holds: Password Safe for Windows shows
non-ASCII text that ncpwsafe saved in a V2 file garbled, because it reads it in its ANSI code page.

**Fix:** decode such fields when reading, as the import of the new format will (`dev-plan.md`
§5.8): a field that is valid UTF-8 stays as it is, any other is decoded from a legacy code page,
Windows-1252 unless the user picks another. Until the
new format, Q11 in `dev-plan.md` asks whether `ReadDb()` should do this now, and what saving such
a file should then do. First add a test with a V2 fixture whose fields are in Windows-1252
(`e2e-mkdb`'s specs need a `\xNN` escape for that: they only have `\n`, `\r`, `\t` and `\\`), and
check what editing does to them.

## 10. A non-ASCII master password from Password Safe for Windows isn't accepted

**Severity:** Important

Password Safe 3.x turns the master password into bytes with the same conversion as the text fields
before it derives the key (`PWSfileV1V2::Open` in its `src/core/PWSfileV1V2.cpp`): on Windows, the
system's ANSI code page. ncpwsafe gives libpwsafe the UTF-8 bytes of what the user types. So for a
V1/V2 database made with Password Safe for Windows and a master password with any character outside
ASCII in it (`café`, `пароль`), ncpwsafe derives a different key and reports a wrong password, though
the user typed the right one. A database that ncpwsafe made with such a password can't be opened in
Password Safe for Windows, for the same reason. ASCII master passwords aren't affected. This follows
from the two programs' code, and hasn't been tried with a real file yet.

**Fix:** when the UTF-8 bytes of the password are refused, try them converted to the legacy code
page (Windows-1252, or the one the user picks, as in #9) before reporting a wrong password, and say
which worked. Add a fixture made by Password Safe for Windows with a non-ASCII password, and a test
that ncpwsafe opens it. The import into the new format does the same (`dev-plan.md` §5.8).
