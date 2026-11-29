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

## 5. Resizing the console doesn't lay out the screen again on Windows

**Severity:** Important

On Windows, when the console window is resized, ncpwsafe keeps drawing at its old size. The TUI
tests found this through MSYS2's tmux, which runs `ncpwsafe.exe` in a pseudo console (ConPTY), the
same way Windows Terminal does: after a resize from 100x30 to 80x24, the pseudo console re-wraps
the old 100-column rows at 80 columns, and the accounts list, dialogs and command bar are never
drawn again at the new size. Every case in `test/e2e/tui/test_resize.py` fails, so `tui.resize`
is skipped on Windows.

The resize reaches the pseudo console, so it is likely that ncurses' Windows console driver
doesn't turn the console's `WINDOW_BUFFER_SIZE_EVENT` into `KEY_RESIZE` (or does, but without
updating `LINES` and `COLS`), and the modal loops never see one. It hasn't been checked yet whether
it happens in classic conhost too, or only through a pseudo console.

**Fix:** check what `ReadKey()` returns after a resize on Windows, in Windows Terminal and in
conhost. If ncurses delivers no `KEY_RESIZE`, either fix the ncurses port (`ports/ncurses`) or
watch for size changes in `ReadKey()` on Windows (`GetConsoleScreenBufferInfo()`, in `Win32.cpp`),
call `resize_term()` and return `KEY_RESIZE`. Then stop skipping `tui.resize` on Windows.

## 6. The unlock prompt cuts long database paths off at 40 characters

**Severity:** Minor

`SafeCombinationPromptDlg::Show()` in `src/SafeCombinationPromptDlg.cpp` shows the database path
in a form field 40 columns wide. The field is dynamic (`O_STATIC` is off), so it holds the whole
path, `GetValue()` returns all of it, and a user who moves into the field can scroll along it.
Only what is shown is cut: the first 40 columns, so a longer path loses its end, and the part that
is lost is the file name, the part that tells the user which database they are unlocking. Windows
paths are usually long (`C:\Users\<name>\Documents\...` is already over 25 characters), so it is
common there. The TUI tests keep their paths short so the tests can see the whole path (the
`\ncpwsafe-e2e` temp directory on Windows, see `test/README.md`).

**Fix (proposed):**

1. Size the field to the path, within limits: `clamp(DisplayWidth(path) + 1, 40, available)`,
   where `available` is the terminal width less the dialog's border, margins and the `Database:`
   label. `Dialog` lays every field out at the widest field's width (`max_field_width_`), so the
   password field widens too, which does no harm. Work the width out again when the terminal is
   resized, in the dialog's resize handler. This alone fixes most paths on a terminal of usual size.
2. When the path still doesn't fit, cut it at the start, not the end, while the field isn't being
   edited: `…/Documents/Banking/accounts.dat`. Add `FitTextStart(text, width, ellipsis)` next to
   `FitText()` in `Utils.{h,cpp}`, measuring with `DisplayWidth()` and using `Theme`'s ellipsis
   symbol (`...` without UTF-8). `Dialog` already draws multi-row fields over an empty form field
   (`TextArea`); give a single-row field a display text the same way, drawn while the field isn't
   active, and when it becomes active, give the form the real value with the cursor at its end, so
   editing works as now.

**Alternative:** no drawing over the field. When the field is set up, move its cursor to the end of
the line (`REQ_END_LINE`), so the form scrolls to show the file name. It is less code, but it shows
no ellipsis, so the user can't see that the start is missing, and whether ncurses keeps a field's
scroll position once it isn't the current field has to be tried.

**Tests:** unit tests of `FitTextStart` (short text, an exact fit, a cut, wide characters at the
cut, a width smaller than the ellipsis); a TUI test that opens a database in a deeply nested
directory and checks that the file name is on screen, with the whole path at 100 columns and the
ellipsis at 60, that moving into the field and pressing Enter still unlocks the file (the value is
kept), and that a resize fits the path again (on Windows, once #5 is fixed).

**Open question, to be resolved later:** the fix (1 and 2) or the alternative. Part 1 is worth
doing either way.

## 7. Typing a non-ASCII character makes ncpwsafe exit on Windows

**Severity:** Important

On Windows, typing a character outside ASCII (`é`, `日`, Cyrillic) in the search bar or in a
dialog field makes ncpwsafe exit at once with exit code 1, the code for leaving without saving, so unsaved changes
are lost. It doesn't crash: the exit code isn't an exception code. Displaying non-ASCII text
works. The TUI tests found it through MSYS2's and Cygwin's tmux, which run `ncpwsafe.exe` in a
pseudo console (ConPTY), like Windows Terminal: `tui.unicode`'s `test_search_and_delete_prompt` and
`test_type_non_ascii_c_locale` are expected to fail on Windows, and the spike
(`test/e2e/spike/tmux-windows-spike.sh`) types `é` in the search bar to show it. It hasn't been
checked yet in classic conhost.

ncpwsafe reads keys with `wget_wch()` in `ReadKey()`, so the likely cause is what ncurses'
Windows console driver returns for a key event that carries a non-ASCII `UnicodeChar` (`ERR`, or
a value a modal loop takes for its exit key).

**Fix:** log what `ReadKey()` gets for `é` on Windows, then fix the case in `ReadKey()` (or in
the ncurses port, `ports/ncurses`). Remove the `expected_failure_if(IS_WINDOWS)` from the two
tests in the same change.

## 8. Wide characters are measured as one column on Windows

**Severity:** Minor

`DisplayWidth()` in `src/Utils.cpp` counts every character as one column on Windows, because
MSVC has no `wcwidth()`. So East Asian wide characters, which take two columns on screen, are
measured at half their width: notes made of them aren't wrapped, and run past the edge of the
field, and titles of them throw off the columns of the accounts list. `wchar_t` is UTF-16 on
Windows too, so characters outside the Basic Multilingual Plane reach `DisplayWidth()` as two
surrogates. `tui.edit`'s `test_notes_wrap_long_lines` is expected to fail on Windows.

**Fix:** compute the width with ICU, which ncpwsafe already uses: 2 for East Asian Wide and
Fullwidth characters (`u_getIntPropertyValue(c, UCHAR_EAST_ASIAN_WIDTH)`), 0 for combining marks
and format characters, decoding UTF-8 to code points rather than through `mbrtowc()`. Check that
ncurses' Windows console driver gives these characters the same widths, then add unit tests of
`DisplayWidth()` with wide characters.
