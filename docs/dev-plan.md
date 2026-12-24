# ncpwsafe development plan

This plan covers the work still to do, in five features plus other planned work:

1. [Password templates](#1-password-templates): named, reusable password generation settings.
2. [UI brush-up](#2-ui-brush-up): visual grouping, highlighting, keys and navigation improvements.
3. [Auto sign-off](#3-auto-sign-off): what's left after the first version: a warning, clearing
   the clipboard, and keeping unsaved changes in a recovery file.
4. [New database format](#4-new-database-format): an encrypted SQLite-based format, in a new
   library, replacing Password Safe V2 as the data store, with import from V1/V2 files.
5. [Releases](#5-releases): what's left after the first release.
6. [Other work](#6-other-work): known bugs, features, and backlog items that aren't part of the
   features above.

Each feature section describes the current state, the proposed design, and the work broken into
milestones that can be merged on their own. [Open questions](#7-open-questions) at the end
need a decision before or during implementation. Known bugs are
GitHub issues labelled `bug` (see "Plans and bugs" in [`AGENTS.md`](../AGENTS.md)).

Work is removed from the plan once it is done; the pull requests and the git history of this file
keep its design. What is built is described in `AGENTS.md`, the man page and the code.

---

## 1. Password templates

### 1.1 Current state

- `PasswordPolicy` (`src/Policy.{h,cpp}`) has five fixed `Composition` values (alpha/digit/symbol,
  alpha/digit, easy-to-read, digits, hex) and a length. You cannot change the character sets.
- `GeneratePasswordDlg` steps through the compositions (Space) and lengths 4–56 in steps of 4 (`<`/`>`).
- The CLI command `--generate-password` takes `--password-count`, `--password-length` and
  `--password-policy`, given as a number `1..5` or as the policy's exact name.
- No settings are saved. Each account's policy is lost when the dialog closes (requested
  items: "Save password policy to account entry", "Diceware passwords", "Fix password policies").
- `MakePassword()` draws from `std::random_device` through `std::uniform_int_distribution`.
  `RandomState` (`src/RandUtils.h`), a seeded `std::mt19937`, is only for test data.

### 1.2 Concepts

A **password template** is a named set of generation settings. There are two kinds:

| Kind         | Produces                                         | Example                               |
|--------------|--------------------------------------------------|---------------------------------------|
| `passphrase` | Words drawn from a word list, joined by a separator | `Crumpet-Velvet-Absorb-Tidal7`     |
| `random`     | Random characters from a configured character set   | `q7#Lm2!vZx9@Rt4k`                 |

Both kinds can limit the length. A passphrase sets a word count, and can also set a minimum and
maximum total character count. A random string sets a character count.

Templates can be:
- picked in the Generate Password dialog,
- linked to an account, so "generate" on that account uses its template by default,
- selected by name on the CLI to print lists of passwords.

### 1.3 Template settings

Settings marked **(requested)** come from the feature request. The rest are suggested additions.

#### Common to both kinds

| Setting | Type | Default | Notes |
|---|---|---|---|
| `name` | string | — | **(requested)** Unique key, also used on the CLI. |
| `kind` | `passphrase` \| `random` | — | **(requested)** |
| `description` | string | `""` | Shown in the template picker. |
| `min_length` / `max_length` | int | — / — | **(requested)** Limits on total length. For a passphrase, a result outside the limits is regenerated. Many sites cap passwords at a maximum length, so this is useful. |
| `min_entropy_bits` | int | none | Refuse to save a template, or warn, if its estimated entropy is below this value. |

#### `random` kind

| Setting | Type | Default | Notes |
|---|---|---|---|
| `length` | int | 20 | **(requested)** |
| `lowercase` | bool | true | **(requested)** "letters" |
| `uppercase` | bool | true | **(requested)** "caps" |
| `digits` | bool | true | **(requested)** |
| `symbols` | bool | true | **(requested)** Uses the default symbol set (`!#$%&*@^`, the current `COMP_SYMBOL`). |
| `custom_symbols` | string | `""` | **(requested)** Replaces the default symbol set when not empty. |
| `exclude_ambiguous` | bool | false | Leaves out look-alike characters: `0O o 1lI \| 5S 2Z`. This replaces the current "easy-to-read" composition. |
| `exclude_chars` | string | `""` | Characters a site rejects, for example `'"\`;`. |
| `require_each_class` | bool | true | Each enabled class appears at least once. Done by rejection sampling: regenerate until it passes, rather than forcing characters into place, so the distribution stays uniform. |
| `min_per_class` | map class→int | `{}` | For example `{ "digits": 2 }` for sites that need two digits. |
| `no_leading_trailing_symbol` | bool | false | Some systems reject a symbol in the first or last position. |
| `max_consecutive_repeats` | int | 0 (off) | For example, 2 rejects `aaa`. |
| `charset_preset` | enum | none | Shortcuts: `hex`, `pin` (digits only), `base32` (RFC 4648). These keep today's "digits" and "hex" options working. |

#### `passphrase` kind

| Setting | Type | Default | Notes |
|---|---|---|---|
| `word_count` | int | 5 | **(requested)** Length limit in words. |
| `wordlist` | string | `eff-large` | A built-in name (`eff-large`, `eff-short`) or the path to a file. Files may have one word per line or diceware format (`11111<TAB>word`). |
| `separator` | string | `-` | Can be empty. A `random` option picks from a set of separators for each gap. |
| `capitalization` | enum | `first` | `none`, `first` (first letter of each word), `upper`, `random` (randomly per word). |
| `append_digit` / `append_symbol` | bool | false / false | Adds one digit or symbol at a random word boundary, for sites that require them. |
| `min_word_length` / `max_word_length` | int | none | Filters the word list. Entropy must then be calculated from the filtered list size. |
| `no_repeat_words` | bool | true | |

#### Other per-template metadata (suggested)

| Setting | Type | Notes |
|---|---|---|
| `max_age_days` | int | Marks accounts linked to this template as stale after N days. Shown in the account list (see U-4), using the new format's `password_modified_at` (§4.5). Accounts imported from V1/V2 have no such time until their password next changes. |
| `clipboard_clear_seconds` | int | Override how long until the clipboard is cleared, for high-value accounts. Depends on adding a clipboard timeout feature. |

#### Built-in templates

Ship read-only built-ins that match today's compositions, so `--password-policy=1..5` keeps working
as an alias:

| Built-in name | Equivalent |
|---|---|
| `strong` | random, 20, all classes |
| `alnum` | random, 20, no symbols |
| `easy-to-read` | random, 20, `exclude_ambiguous` |
| `pin` | random, 6, digits only |
| `hex` | random, 32, `charset_preset: hex` |
| `diceware` | passphrase, 6 words, EFF large list, `-` separator |

The built-ins can't be changed or replaced. To vary one, define a user template with its settings
under another name (§1.4).

### 1.4 Storage

Templates belong to the user, not to a database. They are defined by hand in the configuration file,
`ncpwsafe.ini`, with the preferences, and an account refers to its template by name.

#### Configuration files

ncpwsafe reads **one** configuration file: the user's file if it exists, otherwise the system-wide
file if that exists, otherwise neither (built-in defaults only).

| Platform | User file | System-wide file |
|---|---|---|
| Linux, BSD | `$XDG_CONFIG_HOME/ncpwsafe/ncpwsafe.ini` (`~/.config/ncpwsafe/ncpwsafe.ini` when `XDG_CONFIG_HOME` is unset) | `SYSCONFDIR/ncpwsafe.ini`: `/etc/ncpwsafe.ini` for a `/usr` install (Linux packages), `/usr/local/etc/ncpwsafe.ini` for a `/usr/local` install (FreeBSD ports, builds from source) |
| Windows | `%APPDATA%\ncpwsafe\ncpwsafe.ini` (`FOLDERID_RoamingAppData`, as now) | `%ProgramData%\ncpwsafe\ncpwsafe.ini` (`FOLDERID_ProgramData`) |

- `SYSCONFDIR` comes from CMake's `GNUInstallDirs` (`CMAKE_INSTALL_FULL_SYSCONFDIR`), which gives
  `/etc` for the `/usr` prefix and `PREFIX/etc` otherwise, so each platform's packaging gets the right
  place without special cases. It goes into `config.h`.
- The files aren't merged. When the user file exists, the system file is ignored completely, so what
  the user file says is all that applies.
- An administrator can provide templates (for example the company's password rules) and defaults in
  the system file for users who have no file of their own. Nothing in it is enforced.
- `-c/--config=PATH` names the one file to read and write; neither default file is used.
- Errors are reported with the file name and line number.
- The TUI and CLI tests point the system file at their temporary directory, so a
  `/etc/ncpwsafe.ini` on the test machine can't change the results. Use an environment variable read
  only for this, such as `NCPWSAFE_SYSCONFDIR`.

#### Writing the configuration file

ncpwsafe writes a few settings itself: the last database opened (`db-pathname`) and the list of
backups (`backup.N`). Today `Prefs::WritePrefs()` rewrites the whole file from its key/value map,
which drops comments, sections such as the templates (`[template.*]`, below) and `[theme]`, and the
order of the keys. Instead, rewrite only the keys ncpwsafe owns:

- On save, read the file again (so edits the user made while ncpwsafe was running are kept), remove
  every `db-pathname` and `backup.N` key, and write their current values back. There is no tracking
  of which keys changed in the session: the owned keys are always rewritten, which costs nothing and
  keeps the code simple.
- Everything else (comments, blank lines, other keys, sections, their order) is kept as it is.
- Write to a temporary file in the same directory and `rename()` it over the old file, keeping the
  old file's mode (new files get `0600`), so a crash never leaves half a file.
- **No user file yet.** The first write creates the user file. Because the system file is ignored
  from then on, start the new user file as a copy of the system file, if there is one, and rewrite
  the owned keys in the copy. Otherwise the user would lose the system file's templates and defaults
  the first time ncpwsafe saved `db-pathname`. The copy doesn't follow later changes to the system
  file; the man page says so.
- ncpwsafe never writes the system file.

**Library: extend the libconfini fork.** ncpwsafe uses the author's fork of libconfini
(https://github.com/iboisvert/libconfini), pulled with `FetchContent`. libconfini only parses: it
edits its buffer in place while dispatching nodes, and `IniDispatch` says nothing about where a node
was in the file. So keeping comments while writing needs new API in the fork rather than
line-editing code in ncpwsafe. The fork's plan is in its `internal-docs/README.md`. In short:

- The parser reports each node's physical line range in the file (a new loading function, so
  existing callers and the `IniDispatch` layout are unchanged).
- A new editing module (`ini_editor_*`) built on that: load a file, set or delete keys by section
  and name (including deleting every key that matches, for `backup.N`), quote values safely, and save
  atomically, keeping comments, blank lines, order, line endings and any BOM.
- With it, ncpwsafe's save is: load the file into an editor, delete `db-pathname` and every
  `backup.N`, set their current values, save.

Then in ncpwsafe:

- Update the fork's pinned commit hash in `cmake/ResolveDependencies.cmake` to take the editor.
- `Prefs`' read handler (`IniHandler` in `src/Prefs.cpp`) takes only keys outside sections today.
  Reading `[theme]` and `[template.NAME]` keys means telling them apart by the node's section
  (`append_to`).

Alternatives, if extending the fork turns out to be too much work: mINI
(https://github.com/metayeti/mINI, MIT, header-only), whose README says it "only writes changes and
updates and preserves custom formatting and comments", or SimpleIni
(https://github.com/brofield/simpleini), which "preserves comments ... where possible". Either would
replace libconfini rather than extend it. A different format isn't simpler: TOML libraries
re-serialize their value tree (toml++ doesn't mention keeping comments; toml11 keeps comments
attached to values but not the rest of the layout), and JSON has no comments.

#### Templates in the configuration file

```ini
# Template used when an account has none
default-template = memorable

[template.work-sso]
kind = random
description = Corporate SSO: 16-64 chars, no quotes
length = 24
custom_symbols = !@#$%^&*-_=+
exclude_chars = '"`

[template.memorable]
kind = passphrase
word_count = 5
separator = -
capitalization = first
append_digit = true
max_length = 40
```

- One section per template, `[template.NAME]`. The keys are the settings in §1.3, with the defaults
  in §1.3 for keys left out. `min_per_class` uses one key per class (`min_per_class.digits = 2`).
  Other sections (such as `[theme]`, §2.3) and top-level keys are the preferences.
- The built-in templates (§1.3) are always there. A section with a built-in's name is an error, so a
  built-in always means the same thing.
- Errors (an unknown kind or key, an invalid value, a template that can't be satisfied, for example a
  length of 8 with 3+3+3 required characters) are reported with the file and line number. The
  template with the error is left out, and the others still load.
- The file holds no secrets, so it isn't encrypted.

#### Links from accounts

An account refers to its template by name, in the `template` column of the new database format
(§4.5). The column is empty for accounts that use the default.

- A name rather than a UUID, because the user writes the names, can read them in the TUI and in an
  export, and the same name can mean a template on each of their computers (or in the system file). A UUID would survive a rename, but would have to be written into the file by hand.
- Renaming a template leaves accounts pointing at the old name. An account whose template isn't
  defined uses the default, and the account details show "work-sso (not found, using the default)",
  so the problem can be seen and fixed by renaming back or linking the account again.
- Accounts in V1/V2 files have no `template` field; they use the default template until they are
  imported (§4.8).
- Generated passwords are never stored anywhere but in the account itself.

### 1.5 Word lists

- Embed the EFF large list (7,776 words, about 12.9 bits per word) and the EFF short list (1,296 words,
  about 10.3 bits per word) in the source, the same way `en_CA.dat` and `ru.dat` are compiled in with
  `#include`. The untracked `eff_large_wordlist.txt` in the repo root (diceware format) is the source;
  add a small CMake step or script that turns it into a `.dat` file. EFF publishes the lists under
  CC BY 3.0 US, so add attribution to the README.
- Load user word lists from a file path, removing duplicate words. Warn when fewer than 1,000 unique
  words remain.

### 1.6 CLI

Keep the existing options working, and add:

```
--generate-password [--template=NAME] [--password-count=N] [--password-length=N]
--list-templates                 List built-in and user templates with entropy estimates
--show-template=NAME             Print a template's settings, as a `[template.NAME]` section
```

- `--template` and `--password-policy` cannot be used together. Map `--password-policy=N` to the
  matching built-in.
- `--password-length` overrides the template's `length`, or its `word_count` for a passphrase. Reject it
  if the result breaks `min_length` or `max_length`.
- Without `--template`, use `default-template` from the configuration files, or `strong`.
- None of these need a database: templates come from the built-ins and the configuration files.
- Print one password per line to stdout and errors to stderr, so output can be piped.
- Optional `--entropy` flag: print the estimated entropy in bits on stderr.
- These options go through the usual path: `options[]`, `ParseArgs`, `ValidateArgs`, `Usage`,
  `InputProgArgs`, `ProgArgs`, and `DEFAULT_*` in `ProgArgs.cpp`.

### 1.7 TUI

- **Generate Password dialog** (`GeneratePasswordDlg`), rebuilt:
  - The top shows the template picker (`Tab`/`Shift-Tab` or a dropdown), with the template's description
    and estimated entropy (for example, "≈ 104 bits, very strong").
  - Below it, the generated password in bold, centered. `Enter` regenerates it.
  - `<`/`>` still change the length or word count for this one generation only; they do not save.
  - `^T` links the selected template to the current account.
- **No template editor or manager.** Templates are written by hand in the configuration file (§1.4).
  The Generate Password dialog shows errors from the files, and `--list-templates` checks them.
- **Account details dialog**: add a read-only "Template:" row showing the linked template,
  "(default)" when none is linked, or "(not found, using the default)" for a name that isn't defined.

### 1.8 Code structure

| New or changed | Responsibility |
|---|---|
| `src/SecureRandom.{h,cpp}` (replaces `RandUtils.h`) | `getrandom()` when `HAVE_SYS_RANDOM_H` is set, otherwise `/dev/urandom` or OpenSSL's `RAND_bytes()`. `uniform(n)` uses rejection sampling, which has no modulo bias. |
| `src/PasswordTemplate.{h,cpp}` | Plain data struct with `Validate()`, `EstimateEntropyBits()` and `Generate(SecureRandom&)`. Replaces `PasswordPolicy`. |
| `src/WordList.{h,cpp}` | Built-in and file-based word lists. |
| `src/PasswordTemplateStore.{h,cpp}` | Reads the `[template.*]` sections of the system or user configuration file with libconfini, through `Filesystem` so tests can mock it, and merges them with the built-ins. Looks up templates by name. Owned by `PWSafeApp`. |
| `Prefs` | Picks the user or the system file, and reads only key nodes, by section. On save rewrites only the keys ncpwsafe owns through the fork's `ini_editor_*` API (§1.4), copying the system file when it creates the user file. |
| `GeneratePasswordCommand`, `GeneratePasswordDlg` | Use the store and templates. |

Zero generated-password buffers after use (the volatile memset in `Utils.cpp`), the same as other
password-handling code.

### 1.9 Testing

- `SecureRandom::uniform`: run a chi-square check of the distribution over many samples. Make the
  random source injectable so tests can use a fixed sequence.
- `PasswordTemplate`: every constraint (class requirements, exclusions, length bounds, repeats,
  passphrase capitalization and separators), plus `Validate()` rejecting templates that can't be
  satisfied.
- Entropy estimates checked against known values (for example, 6 EFF words is about 77.5 bits).
- Configuration: the user file when it exists (the system file ignored), the system file when it
  doesn't, neither, `-c`, and `XDG_CONFIG_HOME`.
- Reading: `[template.NAME]` and `[theme]` keys reach their readers and don't become preferences.
- Saving: `db-pathname` and every `backup.N` rewritten (old backup entries removed), comments,
  blank lines, other keys, sections and their order unchanged, other keys edited by the user during
  the session kept, the file's mode kept, and the user file created as a copy of the system file.
- `PasswordTemplateStore`: reading every setting, defaults for keys left out, errors with file and line (one bad template doesn't stop the others),
  a built-in's name refused, and links to names that aren't defined.
- CLI: `--template` together with `--password-policy`, unknown template names, and that each existing
  `--password-policy=N` matches its built-in.

### 1.10 Milestones

| # | Milestone | Depends on |
|---|---|---|
| P2 | `PasswordTemplate` (random kind) and built-ins; `GeneratePasswordCommand` uses them; `--password-policy` still works. | — |
| P3 | Passphrase kind and embedded EFF word lists. | P2 |
| C1 | Configuration files: the user or the system file, `XDG_CONFIG_HOME`, reading keys in sections, and rewriting only the owned keys with the libconfini editor. | libconfini fork: line ranges and `ini_editor_*` |
| P4 | Templates in the configuration files, `--template`, `--list-templates`, `--show-template`. | P2, C1 |
| P5 | Generate Password dialog rebuilt with the template picker. | P4, U-1 for styling |
| P6 | Account links (`template` column and `^T`); the details dialog shows the template. | P4, P5, D2 |

---

## 2. UI brush-up

### 2.1 Current state

The UI as it is today, as background for the work in §2.4.

- **Theme.** `Theme` (`src/Theme.{h,cpp}`) maps semantic roles to attributes (§2.3). Colour uses the 8
  basic colours over the terminal's own background (`use_default_colors()`). `NO_COLOR`, a terminal
  without colour, or the `theme = mono` pref draws in monochrome. Every role keeps a non-colour cue,
  and the selection is always reverse video. Symbols (`▾ ▸ … ✓ › •`) fall back to ASCII
  (`v > ~ * > *`) when the `LC_CTYPE` locale isn't UTF-8.
- **Accounts list.** One column, drawn by `AccountsWin` without the `menu` library; `AccountList`
  holds the rows, the collapsed groups, the selection and the scrolling, and has no ncurses code.
  - Each group has a heading with a rule and its number of accounts. Accounts without a group come
    first, under "(no group)"; with no groups at all there are no headings.
  - Accounts are indented beneath their heading, with the user name in a muted second column. Long
    titles and user names are cut with an ellipsis.
  - Left on an account goes to its heading, Left on a heading collapses the group, Right expands it
    and then goes to its first account, and Enter or Space toggles a heading. Collapsed groups are
    forgotten when the app exits.
  - Group names are flat: `a.b.c` is one group, not a tree.
- **Title bar.** The top border shows the application title, the file name followed by `*` when there
  are unsaved changes or `[read-only]` (in the warning style), and at the right the selection with its
  position (`Banking › Chequing  3/7`) or the selected group.
- **Command bar.** Keys are drawn as key caps. When the commands don't all fit, the bar ends with
  `^G More`. Commands that don't apply to a read-only database are hidden (`CBOPTS_READONLY`).
- **Help.** `^G` in the accounts list or a dialog opens `HelpWin`, which lists every key of the
  context with its description, built from the `Action` list the window registers with the command
  bar. Search (`/`), Space, Left and Right are registered too. The navigation keys (arrows,
  Home/End, PgUp/PgDn) and the field-movement keys in dialogs (`Tab`, `Shift-Tab`, `Enter`) aren't.
  The overlay doesn't scroll: rows that don't fit are cut off without a sign. Any key closes it.
- **Dialogs.** Built on `Dialog`: a title chip, dimmed labels, fields that can start a section (View
  Account has Account, Credentials and Notes), and the focused field highlighted (white on blue,
  or reverse video). A hidden password shows as 8 bullets whatever its length, and `^V` shows it in
  the secret style. The notes field is 3 rows and edits multi-line text (`TextArea`); text that isn't
  edited, line breaks included, is kept as it was stored. `GeneratePasswordDlg` is still drawn by
  hand rather than with `Dialog`; it is rebuilt in P5.
- **Clipboard.** Copying with `^U` or `^P` is confirmed in the bottom border ("✓ Copied the password
  of Chequing", never the copied text) until the next key. Nothing clears the clipboard afterwards.
- **Search.** `/` opens the search bar. Each key moves to the next account whose title, name, user
  name or notes contain the query (case-insensitive, wrapping around), expanding its group if it is
  collapsed. `^L` goes to the next match, Enter keeps the selection, and Esc goes back to where the
  search started. Group and URL aren't searched, there is no previous match, and matches aren't
  highlighted.
- **Message boxes.** `MessageBox` wraps its text to the terminal and stays centered, but uses no theme
  roles: errors, warnings and confirmations all look the same. `y`/`n` are handled by a key handler
  passed in by each caller (`YesNoKeyHandler`, `YesNoCancelKeyHandler` in `AccountsWin.cpp`).
- **Keys.** Almost every command is a control key, and the keys for closing differ from window to
  window (U-16):
  - Dialogs save with `^S` and close with `^X`; `Esc` does nothing in them, nor in the accounts
    list, the password generator or message boxes.
  - `Esc` cancels the search (as does `^X`), and the help overlay says `Esc Close`, but any key
    closes it.
  - Message boxes close with `Enter` or answer with `y`/`n`; the save error box cancels with `^X`.
  - No dialog has buttons, so the keys are the only way to save or cancel, and `Enter` moves to the
    next field (except on the unlock prompt, where it unlocks).
  - `ESCDELAY` isn't set, so ncurses waits its default of a second after `Esc` to tell it from the
    start of an escape sequence: an `Esc` key would feel slow as things stand.
  - Some keys clash with what users expect from elsewhere: `^C` changes a password rather than
    copying or interrupting, and `^P` copies the password in the list but generates one in the
    Change Password dialog.
- **Password dialogs.** Change Password (account) and Change Account Database Password ask for the
  new password twice, in fields that show nothing as you type, and the unlock prompt shows nothing
  either. Only the account dialog can show a password (`^V`). There is no way to see what you
  typed, so the second entry is the only check against a typo (U-17).
- **Resizing.** Every window and dialog lays out again on `KEY_RESIZE`. Below
  `PWSafeApp::MIN_TERM_LINES`×`MIN_TERM_COLS` (6×20) the windows are left as ncurses truncated them.
- **Text.** Non-ASCII account text is shown and edited correctly, and `FitText()` and
  `DisplayWidth()` measure it in terminal columns.

### 2.2 Goals

1. Make structure easy to see: group headings, section headings, and focus should stand out at a glance.
2. Make navigation faster, especially in databases with hundreds of accounts.
3. Keep it usable on monochrome terminals, `TERM=linux`, and under `NO_COLOR`.

### 2.3 Theme system

Code draws text with `Theme::Attr(Role)` or `ScopedAttr`, never with raw attributes or colour pairs.
`SetAttrs()` sets a window's attributes without dropping the colour pair. The roles as built:

| Role | Colour | Monochrome | Used for |
|---|---|---|---|
| `TITLE` | bold, white on blue | bold + reverse | Application, dialog and help titles |
| `HEADING` | bold, cyan | bold + underline | Group headings, dialog sections |
| `LABEL` | dim | dim | Field labels |
| `FIELD` | underline | underline | Input fields |
| `FIELD_FOCUS` | bold, white on blue | reverse | The field with the cursor |
| `SELECTION` | bold, cyan, reverse | reverse | The selected row |
| `SECRET` | bold, green | bold | Shown passwords, the generated password, the bullets |
| `MUTED` | dim | dim | User names in the list, counts, rules |
| `KEY` / `KEY_DESC` | bold + reverse / normal | the same | Command bar and help keys |
| `ERROR` / `WARNING` / `SUCCESS` | bold red / yellow / green | bold | `[read-only]` and `*` (warning), copy confirmation (success); `ERROR` is unused |

No role draws bold black text, which many terminals draw as dark grey, and none uses yellow as a
background, which many palettes draw as dark orange or brown (`ThemeTest.NoBoldBlackText`). Keep it
that way in `[theme]` overrides and `light`.

ncurses' Windows console driver draws dim as a grey background and bold as a brighter foreground,
which turns the black text of reverse video dark grey. So on Windows (`Theme::Terminal`) no role
is dim, and the reverse video roles (`SELECTION`, `KEY`, the monochrome `TITLE`) aren't bold:
labels and user names are plain text there, and the selection is black on cyan.

Remaining theme work:

- **Message boxes and the search bar** don't use roles yet (U-11). `ERROR` is meant for error
  messages.
- **`[theme]` overrides** in the INI prefs, for example `heading = bold cyan` or
  `selection = black on cyan`, and a built-in `light` theme for light backgrounds, selected with
  `theme = light`. With `use_default_colors()` the current colours already work on most light
  backgrounds, so check whether `light` is still needed before building it; yellow (warning) is the
  most likely problem.
- **`--no-color`** on the command line, the same as `NO_COLOR` or `theme = mono`. Optional, since
  both of those already work.
- Roles that were planned but aren't needed yet: `field_readonly` (read-only dialogs make the fields
  uneditable but draw them the same), `selection_inactive` (only one list exists), and
  `search_match` (U-7). Add them with the feature that needs them.
- Define the colour pairs again after `KEY_RESIZE` only if a terminal is found that resets them.

### 2.4 Remaining usability improvements

Ordered from most to least useful for the effort.

**U-2. Nested groups.** Show nested groups (`a.b.c`, the Password Safe convention) as a tree, with
a heading per level. Collapsed groups stay forgotten when the app exits: saving them would put group
names, which say what kinds of accounts the database holds, in the prefs file in plaintext.

**U-3. Detail pane.** On wide terminals (≥ 120 columns), show the selected account's details (group,
title, user, URL, email, notes preview; password masked) in a read-only pane on the right, so you
don't have to open a dialog just to look. It updates as the selection moves. The single-column list
leaves room for it.

**U-4. Richer rows.** Show the URL host when there is room. Optionally mark accounts
linked to a template that has `max_age_days` set (§1.3).

**U-6. Help.**
- Scroll the help overlay when its rows don't fit, or at least show that some are cut off.
- List the navigation and field-movement keys too, by registering them as actions that the command
  bar leaves out (a flag on `Action`), so the help and the man page can list every key.

**U-7. Better search.**
- Filter as you type: show only matching accounts (and their headings) instead of moving to the next
  match.
- Highlight the matched text with a new `search_match` role, and show the match count in the title
  bar status ("2 of 5").
- Search the group and URL too. Fuzzy matching is optional.
- A previous-match key: `Alt-Q`, as in nano, to go with `Alt-W` for the next match (U-16).

**U-8. Keyboard navigation polish.**
- No type-to-jump, Vim keys (`j`/`k`, `g`/`G`) or plain letter keys for commands in the accounts
  list (U-16). Navigation stays with the arrows, Home/End, PgUp/PgDn, Left/Right and `^W`.
- Optional: copy the URL with a key, alongside `^U` and `^P`.

**U-9. Password reveal and clipboard.** Hide a shown password again after a while or when the focus
leaves the field, and clear the clipboard after a timeout with a countdown in the confirmation
("Password copied, clears in 30 s"). The clipboard timeout also serves §1.3's
`clipboard_clear_seconds` and auto sign-off's S3.

**U-10. Read-only commands.** Dim the editing commands in the command bar and the help instead of
hiding them, so you can see that they exist. `CommandBarWin` would need a "disabled" state for
actions, drawn in `MUTED`.

**U-11. Confirmations and messages.** Give `MessageBox` a kind (error, warning, confirmation,
information) drawn with the `ERROR`/`WARNING`/`SUCCESS` roles: a coloured border or a prefix. Move the
`y`/`n`/Esc handling from the callers' key handlers into `MessageBox`, with a default button shown in
`FIELD_FOCUS`. Show errors from the libpwsafe `ResultCode` as readable text.

**U-12. Mouse support (optional).** `mousemask()` for clicking list rows and headings, scroll-wheel
scrolling, and clicking command bar entries. Off by default; enabled with the `mouse = true` pref.

**U-13. Minimum-size handling.** Below a minimum layout (for example 40×10), show a centered message
("Terminal too small: 32×8, need 40×10") instead of truncated windows. Today's limit is 6×20, below
which `HandleResize()` leaves the windows as ncurses truncated them.

**U-14. Help on first run.** When there is no prefs file, show a short message pointing to `^G`.

**U-15. Open the account's URL.** A key, `^O` for example, in the accounts list and in the account
dialog, that opens the selected account's URL in the default browser: `xdg-open` on Linux,
`ShellExecuteW()` on Windows (in `src/Win32.cpp`). Today the user has to view the account, read the
URL and type it into a browser. The URL comes from the database, so open only `http://` and
`https://` URLs (add `https://` to a URL with no scheme, or refuse it), so that an imported database
can't make ncpwsafe run a program or open a local file, and don't go through a shell. Show a message
when the account has no URL or the browser can't be started. As with `NCPWSAFE_XCLIP`, let an
environment variable replace the opener, so that the TUI tests can check the URL it gets. The
command bar, the help, the man page and the TUI tests need the new key.

**U-16. Consistent keys.** The same key should do the same thing in every window. TUI programs
share no standard for keys (Emacs, Vim, nano and tmux all differ), so the rule is:
- **Actions keep their control keys:** add (`^A`), delete (`^D`), copy (`^U`, `^P`), save (`^S`),
  change password (`^C`) and so on. No plain letter keys and no function keys for actions.
- **Moving around and backing out use the keys most programs share:** `Esc` to close, `Enter` for the
  default, `Tab` between fields. Search uses nano's keys: `^W` to search and `Alt-W` for the next
  match.

In detail:
- **`Esc` always backs out** of the top window: it cancels a dialog (asking first when there are
  changes, like `^X` today), answers "no" or cancels a message box, closes the help and the password
  generator, and cancels the search. In the accounts list it does nothing, so that pressing it once
  too often doesn't quit. Set a short `ESCDELAY` (`set_escdelay()`, about 50 ms, unless the user set
  the `ESCDELAY` environment variable) so `Esc` acts at once; check that the arrow and function keys
  still work over SSH and in tmux with it.
- **Buttons in dialogs.** Draw `Save` and `Cancel` (or `Close` for a read-only dialog) at the bottom
  of every `Dialog`, after the last field in the `Tab` order and drawn with `FIELD_FOCUS` when
  focused. `Enter` on a button presses it; `Enter` on the last field moves to the default button
  (`Save`), so filling a dialog in is a series of `Enter`s. `^S` and `^X` keep working. The password
  generator, rebuilt on `Dialog` in P5, gets the same buttons.
- **Message boxes** get buttons too, with `Enter` pressing the default and `Esc` cancelling (U-11
  covers the drawing; the keys are this item).
- **Search** uses nano's keys: `^W` opens the search bar, and `Alt-W` goes to the next match, both
  in the accounts list and in the search bar. `/` and `^L`, today's keys, are removed. The
  previous-match key is U-7.
- **`Alt` keys and `Esc`.** Terminals send `Alt-W` as `Esc` followed by `w`, so `ReadKey()` has to
  tell them apart: after an `Esc`, wait up to `ESCDELAY` for another key, and return `Alt` plus that
  key if one comes, or a plain `Esc` if not. This is why `ESCDELAY` can't be too short over a slow
  SSH link. Terminals set to send 8-bit meta characters (`w` with the high bit set) aren't handled;
  check how ncurses' Windows console driver reports `Alt`, and whether tmux passes it through
  unchanged. The search bar must not insert the `w` of `Alt-W` into the query. `CommandBarWin` and
  the help show the key as `M-W`, as nano does.
- **The help overlay** closes with `Esc`, `^G` or `q`, and the other keys scroll it (U-6), so it no
  longer closes on any key.
- Write the conventions in `AGENTS.md` (actions are control keys, `Esc` backs out, `Enter` takes
  the default, `Tab` moves between fields and buttons, `^W`/`Alt-W` search) so new windows follow
  them, and list every key in the help and the man page (U-6). The TUI tests that send `^S` and `^X`
  keep passing; those that send `/` and `^L` change to `^W` and `Alt-W`. Add tests for `Esc`, the
  buttons, `Enter` on the last field, and `Esc` not being taken for `Alt` when no key follows it.

**U-17. Show the password in password dialogs.** Give the dialogs that take a password (the unlock
prompt, Change Password, Change Account Database Password) a "Show password" check box, toggled
with `Space` when focused (and `^V`, the key the account dialog already uses).
- While it is checked, the password fields show their text in the `SECRET` style, and the Confirm
  field is removed (or, if `Dialog` can't drop a row easily, disabled and drawn in `MUTED`): you can
  see the password, so typing it twice adds nothing, and validation doesn't compare the two.
- While it is unchecked, the fields show bullets as you type (rather than nothing, as today), and
  the Confirm field is required as now. Unchecking it clears the Confirm field, so the password has
  to be typed again to be checked.
- It starts unchecked every time, so a password isn't shown to someone looking over your shoulder
  unless you ask. Don't save the choice in the prefs.
- A generated password (`^P` in Change Password) fills the field and checks the box, so you see what
  was generated.
- Out of scope: the terminal prompts of `--change-password` and `--test-db`, which can't show the
  password as you type and keep asking twice.
- Needs: a check box field in `Dialog` (a one-row field drawn as `[x]`/`[ ]`), showing and hiding a
  field's text at run time (the account dialog's `^V` already switches between bullets and text),
  and removing or disabling a field at run time. Tests: unit tests for the validation with and
  without the box, and TUI tests for each dialog.

### 2.5 Accessibility and compatibility

- Never use colour as the only signal: every role in §2.3 keeps a bold, underline, reverse or symbol
  cue. Keep this for new roles.
- Test with 8 and 256 colours, `TERM=linux`, `TERM=screen`/tmux, the Windows console, `NO_COLOR=1`,
  and light and dark backgrounds. The TUI tests cover only tmux with `TERM=screen`.
- ASCII symbols are used when the `LC_CTYPE` locale isn't UTF-8 (`Theme::Sym`). Lines use ncurses
  ACS characters, which fall back on their own.

### 2.6 Code structure

| File | Change |
|---|---|
| `src/Theme.{h,cpp}` | `[theme]` overrides and `light` (U-1). |
| `src/AccountList.{h,cpp}` | Nested groups (U-2), filtering (U-7). |
| `src/HelpWin.{h,cpp}` | Scrolling (U-6); closes only on `Esc`, `^G` or `q` (U-16). |
| `AccountsWin` | The detail pane layout (U-3); `^W` and `Alt-W` (U-16). |
| `CommandBarWin` | Disabled actions (U-10), actions hidden from the bar but shown in the help (U-6). |
| `Dialog` | `Esc`, buttons (U-16), check boxes, fields shown, hidden or removed at run time (U-17). |
| `MessageBox` | Kinds and roles, built-in `y`/`n`/Esc, default button (U-11, U-16). |
| `ChangePasswordDlg`, `ChangeDbPasswordDlg`, `SafeCombinationPromptDlg` | "Show password" check box (U-17). |
| `SearchBarWin` | Filtering, match count, previous match (U-7); `Alt-W` (U-16). |
| `ReadKey()` (`Utils`) | `Alt` keys sent as `Esc` and a key (U-16). |
| `DetailPaneWin` (new) | Read-only detail view (U-3). |
| `Prefs` | `[theme]` overrides, `mouse`. |

### 2.7 Testing

- Unit: parsing `[theme]` overrides (valid and invalid), nested groups and filtering in
  `AccountList`, the help overlay scrolling, and message box kinds and keys.
- TUI tests for each item's keys and screens, next to the existing tests of the list, the help, the
  title bar and the dialogs.
- Manual checklist for each milestone: the terminal matrix in §2.5, resizing in every window,
  read-only mode, and an empty database.

### 2.8 Milestones

| # | Milestone | Depends on |
|---|---|---|
| U-1 | `[theme]` overrides, the `light` theme if still needed, `--no-color` (§2.3). | — |
| U-11 | Message boxes. | — |
| U-6 | Help scrolling, and the navigation and field keys in the help. | — |
| U-16 | Consistent keys: `Esc` everywhere, buttons in dialogs, nano's search keys (`^W`, `Alt-W`). Actions keep their control keys. | U-11 for message box buttons, U-6 for help scrolling |
| U-17 | "Show password" in the password dialogs, with no Confirm field while shown. | — |
| U-7 / U-8 | Search and navigation polish. | — |
| U-2 / U-4 | Nested groups, URL hosts, marks for stale passwords. | U-4's marks: P4, D2 |
| U-9 / U-10 | Re-hiding a shown password, the clipboard timeout, dimmed read-only commands. | — |
| U-3 | Detail pane. | — |
| U-12 / U-13 / U-14 | Mouse, minimum-size handling, first-run help. | — |
| U-15 | Open the account's URL. | — |

---

## 3. Auto sign-off

Protects a user who walks away from the computer with ncpwsafe running.

### 3.1 Current state

After the `auto-sign-off` pref's period without a key press (default `5m`, `0` is off), ncpwsafe
discards unsaved changes, wipes the database from memory, clears the screen and exits 124
(`EXIT_AUTO_SIGN_OFF`), with a message on stderr. Time asleep counts. See "Auto sign-off" in
`AGENTS.md` for how it works, and the man page for the preference. Left: the warning (S2), clearing
the clipboard (S3) and the recovery file (S4).

### 3.2 Warning and clipboard

- **Warning before sign-off (S2).** For the last 30 seconds (or less, for short periods), show a
  countdown in the command bar: "Signing off in 30 s, press any key to stay". The key that cancels
  the warning is discarded rather than acted on, so pressing `^D` to stay doesn't delete an account.
- **Clear the clipboard (S3).** A password copied with `^P` stays on the clipboard after sign-off.
  Clear the clipboard on sign-off if ncpwsafe copied a secret during the session. This shares code
  with the clipboard timeout in §1.3 and U-9.
- Tests: TUI tests with `auto-sign-off = 2s` in the test's preferences file, as
  `tui/test_auto_sign_off.py` does.

### 3.3 Recovery file for unsaved changes

Today a sign-off loses every unsaved change. With this feature, ncpwsafe saves the changes to an
encrypted recovery file next to the database, and offers them back the next time the database is
opened. The recovery file records which fields of which accounts were changed, so restoring merges
only those fields into the database. A sign-off still never writes the database itself, so a change
the user didn't save never reaches it without the user's say-so.

This needs the new format (§4): the recovery file is a `.ncpwsafe` file, and the format stores the
change state of every field (§4.5). It works the same whatever the database's own format, so a V2
database gets a `.ncpwsafe` recovery file too.

#### Change tracking

Today `AccountRecord` has one dirty flag per account, and `AccountRecords` one for the collection
(set when an account is deleted). That says that something changed, not what. Track instead:

- for each account, which fields were changed since the database was opened or last saved;
- which accounts were added;
- the UUIDs of the accounts that were deleted, since a deleted account is no longer in `AccountRecords`.

A field set back to its saved value is still counted as changed; comparing with the saved value isn't
worth keeping a second copy of every secret in memory. `ClearDirty()` (on save) clears all of it.
`IsDirty()` keeps its meaning: anything tracked.

#### On sign-off

- If the database has unsaved changes, write them to the recovery file before wiping memory (`AccountDb::Wipe()`),
  then wipe as today. A database without changes, or a read-only one, writes nothing.
- The recovery file holds:
  - each added or changed account, as a whole row, so that it can be put back if it has been deleted
    from the database since;
  - its changes: for each account, whether it was added, changed or deleted, and for a changed account
    the fields that were changed (the `changes` table, §4.5);
  - in `meta`: `kind = recovery`, the pathname of the database it belongs to, and the time of the
    sign-off.
- It's encrypted with the database's password, so it is as safe on disk as the database. It holds
  only changes the user made, never what was typed in an open dialog and not yet submitted.
- **Name.** The database's pathname with the extension `.ncpwsafe-tmp`: `accounts.dat` gives
  `accounts.ncpwsafe-tmp`. Replacing the extension makes `accounts.dat` and `accounts.psafe` in one
  directory share a recovery file, so consider appending instead (`accounts.dat.ncpwsafe-tmp`);
  see Q9.
- Saved like a database (§4.4): to a temporary name in the same directory, then renamed into place,
  owner-only (`0600`). A recovery file left from an earlier sign-off (the user chose Skip) is
  overwritten: the user was offered its changes when the database was opened and chose to leave
  them.
- If the write fails (disk full, directory not writable), the changes are discarded as today, and the
  message says so.
- The message on stderr becomes `Unsaved changes were saved to accounts.ncpwsafe-tmp.` (or
  `Unsaved changes could not be saved and were discarded.`). The exit status stays 124.
- A sign-off mustn't prompt or wait for input. Writing the file adds one key derivation (Argon2id,
  about a second, §4.3); reuse the database's derived key if the library allows it, so the sign-off
  stays quick.

#### On opening the database

- When the TUI opens a database (`Operation::OPEN_DB`), it checks for that database's recovery file.
  It doesn't scan the directory for other files that match the pattern.
- The unlock prompt is shown as usual, and the password unlocks both the database and the recovery
  file. If the recovery file doesn't open with it (the database password was changed by another
  program since), ask once for the recovery file's password; Cancel is treated as Skip.
- ncpwsafe reads the changes from the recovery file, with no comparison of the two files needed, and
  shows them in a dialog over the accounts list:
  - accounts added, deleted and changed, each by group and title;
  - for a changed account, the fields that were changed (`Password`, `Notes`, `User name`, ...), with
    the value from the recovery file and the value in the database now, for fields that aren't secret.
    Password values are never shown, only "changed";
  - a mark on each change that the database no longer matches: a changed account that has been deleted
    from the database since (restoring puts it back as `Title (RESTORED)`, see below), or an added
    account whose UUID is now in the database (restoring treats it as changed in every field).
  - The list scrolls, so a long one fits on any terminal (the help window's scrolling, U-6).
- The dialog asks **Restore unsaved changes?**:

| Key | Answer | Result |
|---|---|---|
| `y` | Yes | Merge the changes into the database: add the added accounts, delete the deleted ones, and for each changed account set only the changed fields. Back up the database as before any save (`backup-before-save`, `backup-count`), save it, and only then delete the recovery file. |
| `n` | No | Delete the recovery file and open the database as it is. Ask "Delete the unsaved changes?" first, since this can't be undone. |
| `s`, `Esc` | Skip | Leave the recovery file and open the database as it is. The question comes back the next time the database is opened. |

- **An account deleted from the database since.** If the recovery file has changes to an account that
  is no longer in the database, restoring puts the whole account back from the recovery file, not
  only its changed fields, and changes its title to `{title} (RESTORED)`, for example
  `Chequing (RESTORED)`. The new title shows the user that the account had been deleted, so they can
  check it and delete it again if they meant to. The account keeps its UUID, so its other links (the
  template, §1.4) still work.
- Merging fields rather than replacing the file keeps changes made to the database after the sign-off
  (by another program or another copy of ncpwsafe), as long as they are to other fields or accounts.
  For a field changed in both, the recovery file wins; the dialog shows the current value next to the
  restored one, so the user sees what will be overwritten.
- The merge is saved straight away, so that deleting the recovery file can't lose the changes. If the
  save fails, the recovery file is kept, and the merged changes stay in the open database as unsaved
  changes.
- If the recovery file is damaged, isn't a recovery file (`meta.kind`), or belongs to another
  database (`meta` pathname), say so and treat it like Skip, leaving it for the user to look at.
- The CLI commands don't offer to restore. `--export-db` and `--change-password` print a warning to
  stderr when a recovery file exists, because they work on the database without its unsaved changes.
  `--change-password` doesn't change the recovery file's password.

#### Code

| New or changed | Responsibility |
|---|---|
| `AccountRecord`, `AccountRecords` | Per-field change state, added accounts and deleted UUIDs, in place of the dirty flags. Unit-tested. |
| `RecoveryFile` (new) | The recovery file's pathname for a database; writing the changed accounts and their change state through `libncpwsafe` (temporary name, rename, `0600`); reading them back; deleting it. Uses `Filesystem`, so it can be tested with a mock. |
| `AccountDb::Merge()` (new) | Applies a set of changes to the records: add, delete, set fields, and put back a changed account that has been deleted as `{title} (RESTORED)`. Unit-tested, including accounts that no longer match. |
| `RecoveryDlg` (new) | The scrolling list of changes and the Yes/No/Skip question. Reads keys with `ReadKey()`, so auto sign-off works while it's open, and handles `KEY_RESIZE`. |
| `PWSafeApp::SignOff()` | Writes the recovery file before `db_.Wipe()`, and records the result for the message in `main.cpp`. |
| `PWSafeApp::OpenAndEdit()` | After unlocking, checks for a recovery file and shows `RecoveryDlg`. |
| Man page | The recovery file under FILES, the new sign-off messages, and the CLI warnings. |

#### Testing

- Change tracking unit tests: editing a field marks only that field, adding and deleting accounts,
  deleting an added account (nothing to record), and `ClearDirty()` on save.
- `AccountDb::Merge()` unit tests: each kind of change, a field changed in both, a changed account
  deleted from the database (put back whole, titled `{title} (RESTORED)`, with every field from the
  recovery file), an added account whose UUID exists.
- `RecoveryFile` unit tests: the pathname for names with and without an extension, a round trip of
  the change state, overwriting an existing recovery file, a failed write leaving no file behind.
- TUI tests (a new `tui/test_recovery.py`), with `auto-sign-off = 2s`:
  - Sign-off with unsaved changes writes the recovery file and leaves the database unchanged
    (`assertDbContains`); the message names the file. Without changes, no file is written.
  - Opening the database again lists the changed fields, without any password values.
  - Yes: the database has the changes, other fields are as they were, a backup was made, and the
    recovery file is gone. With the database changed by another program after the sign-off, its
    changes to other fields are kept, and a changed account it deleted comes back as
    `{title} (RESTORED)`.
  - No: the database is unchanged and the recovery file is gone.
  - Skip: both are unchanged, and the question comes back the next time.
  - A recovery file with a different password, a damaged one, and one for another database.
- CLI tests: `--export-db` warns when a recovery file exists.

### 3.4 Milestones

| # | Milestone | Depends on |
|---|---|---|
| S2 | Countdown warning in the command bar. | — |
| S3 | Clear the clipboard on sign-off. | Shares code with a clipboard timeout (U-9) |
| S4 | Recovery file: per-field change tracking, saving the changes on sign-off, and merging them into the database when it is opened (§3.3). | D2 (the recovery file is a `.ncpwsafe` file with the `changes` table); uses the help window's scrolling (U-6) |

---

## 4. New database format

Replace the Password Safe V2 format as ncpwsafe's data store with a new encrypted format: an SQLite
database, encrypted and authenticated as a whole. Support for the format is built as a separate C
library, like libpwsafe, which ncpwsafe imports with `FetchContent`. A new import command, in the CLI
and the TUI, converts a Password Safe V1 or V2 file to the new format.

The library is `libncpwsafe` (C prefix `ncpw_`), and its files use the extension `.ncpwsafe` and the magic `NCPWSAFE`.

### 4.1 Why replace V2

- **Weak cryptography.** V1/V2 use Blowfish (64-bit blocks) and a SHA-1 based key derivation with a small, fixed work factor, so the password can be guessed quickly from a stolen file. The file has no
  authentication: changes to the ciphertext aren't detected.
- **Fixed, small set of fields.** No field for templates (§1), timestamps, password history, or
  anything else. libpwsafe can only add fields the V2 format already has.
- **Every feature has to work around it.** There is nowhere to store an account's template (§1.4).
- V3, Password Safe's current format, fixes some of this (Twofish, SHA-256 key stretching, HMAC) but
  is still a fixed record format, and libpwsafe doesn't support it.

### 4.2 Goals

1. Strong, current cryptography: a memory-hard password KDF and authenticated encryption, with
   parameters stored in the file so they can be raised later.
2. A flexible schema that can grow (templates, timestamps, history) through versioned migrations.
3. Decrypted data never written to disk: no plaintext journal, temporary or WAL files.
4. Safe saving: a crash or a full disk never leaves a broken database.
5. Lossless import of V1/V2 files, and no change to the source file.
6. A small, documented format that can be read again in 20 years, specified independently of the
   code.

### 4.3 Encryption: options considered

| Option | How it works | Verdict |
|---|---|---|
| **SQLCipher** | A fork of SQLite that encrypts each page (AES-256-CBC, HMAC-SHA512 per page) and derives the key with PBKDF2-HMAC-SHA512. | Mature and widely used, and saves only the changed pages. But PBKDF2 isn't memory-hard, it replaces the system SQLite (symbol clashes if anything else in the process uses SQLite), it needs OpenSSL, LibTomCrypt or NSS as its crypto provider, and packaging varies between distros and vcpkg. Incremental page writes don't matter for a database of a few hundred accounts. |
| **SQLite3 Multiple Ciphers** | An SQLite amalgamation with page encryption (ChaCha20-Poly1305, AES, Ascon) built in. | Self-contained and permissively licensed, but also page-level with PBKDF2-style KDFs, and less widely reviewed. |
| **SQLite SEE** | SQLite's official encryption extension. | Commercial licence. Ruled out. |
| **Field-level encryption** | A plain SQLite file with secret columns encrypted by the application. | The file shows titles, groups, URLs, counts and structure unless every column is encrypted, which loses the benefit of SQL. Ruled out. |
| **Whole-file envelope** (recommended) | The SQLite database lives only in memory. On save it is serialized (`sqlite3_serialize()`), encrypted with an AEAD under a random data key, and written in one piece; on open it is decrypted and loaded with `sqlite3_deserialize()`. | Plaintext never reaches the disk, because an in-memory database has no journal or temporary files. Any KDF and AEAD can be used, the whole file is authenticated (header included), it works with an unmodified SQLite, and the format is simple to specify and review. The cost: the whole file is rewritten on each save and held in memory, which is what ncpwsafe already does with V2. |

**Recommendation: the whole-file envelope**, using **libsodium** for the cryptography:

- **KDF: Argon2id** (`crypto_pwhash`), memory-hard. Defaults: 256 MiB and 3 passes (libsodium's
  "moderate" limits), which takes about half a second to a second to open. The parameters are stored
  in the file. `ncpw_db_create()` accepts lower limits for small machines, with a floor (for example
  64 MiB, 2 passes). When the stored parameters are below the current defaults, the next save
  upgrades them.
- **AEAD: XChaCha20-Poly1305** (`crypto_aead_xchacha20poly1305_ietf_*`). Its 24-byte nonce can be
  random on every save with no risk of reuse.
- **Memory:** `sodium_malloc()` for keys (guarded and locked pages), `sodium_memzero()` to wipe,
  `randombytes_buf()` for salts, nonces and keys.

libsodium is packaged by every Linux distribution, OpenBSD and vcpkg. Neither nettle (no Argon2) nor
OpenSSL before 3.2 (no Argon2) provides everything needed. ncpwsafe doesn't use nettle, and
libpwsafe uses OpenSSL's libcrypto.

### 4.4 File format (version 1)

All integers are little-endian. The header is authenticated as associated data (AAD) of the payload,
so changing any header byte makes the file fail to open.

**Header**

| Offset | Size | Field |
|---|---|---|
| 0 | 8 | Magic `NCPWSAFE` (no terminating NUL) |
| 8 | 2 | Format version, `1` |
| 10 | 2 | Header length in bytes, including the key slots |
| 12 | 4 | Flags, `0` (reserved) |
| 16 | 1 | Number of key slots, `n` (1 for now) |
| 17 | 98 × n | Key slots |
| … | 24 | Payload nonce |

**Key slot** (98 bytes). The database is encrypted with a random 256-bit **data key**. Each key slot
holds the data key encrypted ("wrapped") with a key derived from one secret:

| Size | Field |
|---|---|
| 1 | Slot type: `1` = password |
| 1 | KDF: `1` = Argon2id v1.3 |
| 4 | KDF passes (`opslimit`) |
| 4 | KDF memory in KiB (`memlimit`) |
| 16 | KDF salt |
| 24 | Nonce for the wrapped key |
| 48 | Wrapped data key: 32 bytes + 16-byte tag, XChaCha20-Poly1305, with the slot's preceding bytes and the magic and version as AAD |

Slots make room for other ways to unlock the same database later, such as a key file or the YubiKey
item in the backlog, without changing the format.

**Payload**: XChaCha20-Poly1305 ciphertext of the plaintext below, followed by its 16-byte tag, with
the whole header as AAD.

| Size | Field (plaintext) |
|---|---|
| 8 | Length of the SQLite image |
| … | The SQLite image (`sqlite3_serialize()`) |
| … | Zero padding to a multiple of 64 KiB, so the file size shows only roughly how much it holds |

**Opening**: read and check the header (magic, version, lengths), derive the slot key with Argon2id,
unwrap the data key (a failure here means an incorrect password), decrypt and authenticate the
payload (a failure here means a corrupt or tampered file), then `sqlite3_deserialize()` the image
into an in-memory database and run `PRAGMA quick_check`.

**Saving**: `PRAGMA secure_delete = ON` is always set, so deleted values are zeroed in the image;
`VACUUM` before serializing drops free pages. Encrypt with a new random nonce, write to a temporary
file in the same directory with mode `0600`, `fsync()` it, `rename()` it over the database, and
`fsync()` the directory. On Windows, use `ReplaceFileW()`/`MoveFileExW()` with
`MOVEFILE_WRITE_THROUGH`. If anything fails, the old file is untouched.

**Changing the password** generates a new data key and new slot, not just a re-wrapped key, so a copy
of the old file plus the old password can't decrypt the new file.

**Passwords** are normalized to Unicode NFC before the KDF, so the same password typed on different
systems or keyboards gives the same key. The library takes UTF-8 bytes; ncpwsafe normalizes with ICU,
which it already uses. The format spec states this so other implementations do the same.

**Concurrent use**: the library takes an advisory lock (`flock()`, or `LockFileEx()` on Windows) on a
`<file>.lock` next to the database while it is open for writing. A second ncpwsafe opening the same
file is told it is in use, and can open it read-only.

**Not protected against**: an attacker replacing the file with an older copy of itself (rollback).
Detecting that needs state kept outside the file, which is out of scope.

### 4.5 Schema (version 1)

The schema version is `PRAGMA user_version`, separate from the file format version. The library
migrates older schemas when it opens a file and refuses files with a newer schema or format version
than it knows, rather than risk losing data.

```sql
CREATE TABLE meta (              -- Database-wide settings
    key   TEXT PRIMARY KEY,      -- e.g. 'created_by', 'imported_from'
    value TEXT
);

CREATE TABLE entries (           -- Accounts
    id          INTEGER PRIMARY KEY,
    uuid        BLOB NOT NULL UNIQUE CHECK (length(uuid) = 16),
    group_path  TEXT NOT NULL DEFAULT '',   -- Password Safe convention: 'a.b.c'
    title       TEXT NOT NULL,
    username    TEXT,
    password    TEXT,
    url         TEXT,
    email       TEXT,
    notes       TEXT,
    template    TEXT,            -- Password template name (§1.4); NULL for the default
    created_at  INTEGER,         -- Unix time in seconds (UTC); NULL when unknown
    modified_at INTEGER,
    password_modified_at INTEGER
);
CREATE INDEX entries_group_title ON entries (group_path, title);

CREATE TABLE entry_fields (      -- Fields without a column, kept so import is lossless
    entry_id INTEGER NOT NULL REFERENCES entries(id) ON DELETE CASCADE,
    type     INTEGER NOT NULL,   -- The Password Safe field type, e.g. FT_FILEPATH (0x65)
    value    BLOB NOT NULL
);

CREATE TABLE changes (           -- Recovery files only (§3.3); empty in a database
    uuid   BLOB NOT NULL CHECK (length(uuid) = 16),   -- The account's UUID
    change TEXT NOT NULL CHECK (change IN ('added', 'changed', 'deleted')),
    field  INTEGER,              -- For 'changed': the field type; NULL otherwise
    UNIQUE (uuid, field)
);
```

- Text is UTF-8. Notes keep their line breaks exactly as stored (§2.1).
- `entry_fields` holds V2 fields the schema has no column for (`FT_NAME`, `FT_FILEPATH`, unknown
  types), so nothing is lost on import, and an export back to V2 (D5) can write them again.
- `changes` records the change state of every field for recovery files (§3.3): a recovery file has
  `meta.kind = 'recovery'`, the changed accounts in `entries`, and one row in `changes` for each added
  or deleted account and each changed field. A deleted account has a row in `changes` but none in
  `entries`. The library opens a recovery file only when asked for one, so it can't be mistaken for a
  database.
- `PRAGMA foreign_keys = ON` on every open.
- Added later through migrations, not in version 1: password history, last-used times (left out on
  purpose: they record behaviour), tags, attachments.

### 4.6 Library: `libncpwsafe`

A separate repository, set up like libpwsafe: C17, CMake presets and toolchains, GoogleTest, a C API
with the same conventions (`PRC_*`-style result codes through an optional `int *rc`, caller-freed
results), and `docs/format.md` holding the specification in §4.4 and §4.5. ncpwsafe pulls it with
`FetchContent` in `cmake/ResolveDependencies.cmake`, like libpwsafe.

**Dependencies:** libsodium, and SQLite. Compile the SQLite amalgamation into the library, with its
symbols hidden, rather than linking the system SQLite. That lets the library set compile options
(`SQLITE_OMIT_LOAD_EXTENSION`, `SQLITE_SECURE_DELETE`, `SQLITE_TEMP_STORE=3` so temporary tables
stay in memory, `SQLITE_DEFAULT_FOREIGN_KEYS=1`) and install a memory allocator that wipes freed
memory (`SQLITE_CONFIG_MALLOC` over `sodium_memzero()` + `free()`), without affecting anything else
in the process. It also makes the format independent of the SQLite version a distribution ships.

**API sketch** (names to be settled with the library):

```c
typedef struct NcpwDb NcpwDb;
typedef struct { uint32_t opslimit; uint32_t memlimit_kib; } NcpwKdfParams;

/* Files */
int  ncpw_db_create(const char *path, const char *password, const NcpwKdfParams *kdf, NcpwDb **db, int *rc);
int  ncpw_db_open(const char *path, const char *password, int read_only, NcpwDb **db, int *rc);
int  ncpw_db_check_password(const char *path, const char *password, int *rc);
int  ncpw_db_save(NcpwDb *db, int *rc);
int  ncpw_db_save_as(NcpwDb *db, const char *path, int *rc);
int  ncpw_db_change_password(NcpwDb *db, const char *new_password, int *rc);  /* takes effect on save */
int  ncpw_db_is_dirty(const NcpwDb *db);
void ncpw_db_close(NcpwDb *db);   /* wipes keys and the in-memory database */
int  ncpw_file_is_ncpwsafe(const char *path);   /* checks the magic only */

/* Entries */
typedef struct NcpwEntry NcpwEntry;   /* uuid, group_path, title, ..., template, extra fields */
int  ncpw_entries_list(NcpwDb *db, NcpwEntry **entries, size_t *count, int *rc);
int  ncpw_entry_put(NcpwDb *db, const NcpwEntry *entry, int *rc);   /* insert or update by uuid */
int  ncpw_entry_delete(NcpwDb *db, const uint8_t uuid[16], int *rc);
void ncpw_entries_free(NcpwEntry *entries, size_t count);   /* wipes */

/* Database settings */
int  ncpw_meta_get(NcpwDb *db, const char *key, char **value, int *rc);
int  ncpw_meta_set(NcpwDb *db, const char *key, const char *value, int *rc);
```

The library knows nothing about templates: an entry's `template` is just a name, which ncpwsafe looks
up in the configuration files (§1.4).

**Testing in the library:** known-answer tests for the file layout (a committed test file with a
known password), round trips, wrong password vs corrupt file, every header field changed by one byte,
truncated files, a newer format or schema version, migrations, the lock, save failures (disk full,
read-only directory) leaving the old file intact, and that no file other than the database and the
lock is created next to it. Fuzz the header and payload parsing (libFuzzer or AFL) in CI. Run under
ASan and UBSan.

### 4.7 Changes in ncpwsafe

- **Data model:** `AccountRecord` and `AccountRecords` keep their dirty tracking, but use
  ncpwsafe's own `FieldType` enum instead of libpwsafe's `PwsFieldType`, so the model no longer
  depends on libpwsafe. libpwsafe is then used only to read V1/V2 files.
- **`AccountDb`:** opens new-format files with `ncpw_db_open()` and reads every entry into
  `AccountRecords`. On save it writes the changes back in one transaction (`ncpw_entry_put()` for new
  and changed records, `ncpw_entry_delete()` for deleted ones), then `ncpw_db_save()`. Moving the UI
  onto the library's entries directly can come later; this keeps the change small. The file type is
  found by `ncpw_file_is_ncpwsafe()`, then by trying libpwsafe.
- **V1/V2 files** open read-only, with a message offering to import them (§4.8). ncpwsafe no longer
  writes V1/V2 files.
- **Create a new database:** the TUI offers it when the database in the prefs or
  on the command line doesn't exist, asking for the password twice; the CLI gets `--create-db`.
- **`--change-password`** works on new-format files only; for a V1/V2 file it says to import it
  first. **`--export-db`** reads both. **`--test-db`** and the `e2e-mkdb` test helper write the new
  format (`e2e-mkdb` keeps a flag to write V2, for the import tests).
- **Default database:** `db-pathname` defaults to `$XDG_DATA_HOME/ncpwsafe/passwords.ncpwsafe`
  (`~/.local/share/...`, or `%APPDATA%\ncpwsafe\` on Windows) instead of `~/.pwsafe.dat`.
- **Result codes:** map the library's codes into `ResultCode`, with distinct messages for an incorrect
  password, a corrupt file, a file from a newer version, and a file in use.
- **Backups** (`backup-before-save`, `backup-count`) work unchanged: they copy the encrypted file.
- **`--merge-db`** carries over on `AccountRecords`, with these differences: the `template` column
  is merged as a field; the timestamps (`created_at`, `modified_at`, `password_modified_at`) aren't,
  or every account changed in both copies would conflict on them, so the output takes `created_at`
  from base and the others from the copy whose change it took (the later of the two when fields came
  from both). `entry_fields` rows are merged as fields keyed by their type.
- **Dependencies:** libsodium (pkg-config, and vcpkg for Windows), through the library. Update
  `AGENTS.md`, the README, CI and the devcontainers.
- **Docs:** the man page gets the import and create commands and a FILES entry for the format,
  pointing to the library's `docs/format.md`.

### 4.8 Import from Password Safe V1/V2

**CLI**

```
ncpwsafe --import [--password-file=PATH] [--keep-password]
         [-o,--out=PATHNAME] [--force] SOURCE_FILE
```

- Reads `SOURCE_FILE` (V1 or V2) with libpwsafe, using the password from `--password-file`, or
  prompting for it on the terminal (`PromptForPassword()`), as the other commands do.
- The new database's password is typed at a prompt, twice, as for `--change-password`, or
  `--keep-password` reuses the source's password. Without a terminal, `--keep-password` is
  required, so a weak old password isn't carried over without a choice.
- The output defaults to `SOURCE_FILE` with its extension replaced by `.ncpwsafe`. An existing output file
  is refused without `--force`, as for `--export-db`.
- The source file is never changed, renamed or deleted.
- After writing, the new file is opened again and compared with the source, field by field. Then it
  prints `Imported 42 accounts from pwsafe.dat (Password Safe V2) to pwsafe.ncpwsafe` to stderr and
  exits 0. Any difference is an error, and the new file is removed.

**Mapping**

| V1/V2 | New format |
|---|---|
| `FT_UUID` | `uuid` (16 bytes from the 32 hex digits). V1 records, and V2 records without a UUID, get a new random one. |
| `FT_GROUP`, `FT_TITLE`, `FT_USER`, `FT_PASSWORD`, `FT_URL`, `FT_EMAIL`, `FT_NOTES` | The matching columns, as UTF-8. Text that isn't valid UTF-8 (old files written in a legacy code page) is converted from Windows-1252, and the import reports how many fields were converted. |
| V1 name field (`title  user` joined by the separator) | Split into `title` and `username`, as libpwsafe already does when reading. |
| `FT_NAME`, `FT_FILEPATH`, unknown types | `entry_fields`, unchanged. |
| — | `created_at`, `modified_at` and `password_modified_at` are `NULL` (unknown). `meta.imported_from` records the source format and the import time, not the source path. |

**TUI**

- Opening a V1/V2 file (from the command line, the prefs, or the unlock prompt) shows, after the
  password is accepted: "pwsafe.dat is a Password Safe V2 database. ncpwsafe can only edit it after
  importing it into a new database." with **Import**, **Open read-only** and **Cancel**.
- **Import** asks for the new file's pathname (the `.ncpwsafe` default filled in) and the new password,
  with "Keep the current password" as a choice, then imports and verifies as the CLI does and opens
  the new database. The `db-pathname` pref is set to the new file, so the old file isn't opened next
  time. The message says that the old file was left as it was, and where it is.
- **Open read-only** shows the accounts as today's read-only mode does.
- Later, optional: an "Import into this database" command that merges a V1/V2 file into the open
  database, matching accounts by UUID and asking what to do with conflicts.

### 4.9 Testing in ncpwsafe

- Unit tests: the V1/V2 → new format mapping (UUIDs, the V1 name split, legacy text, extra fields),
  and `AccountDb` saving only changed records.
- CLI tests (`cli/test_import.py`): V1 and V2 fixtures, with and without `--keep-password`, the
  default output name, an existing output without and with `--force`, a wrong source password, a
  source that isn't a Password Safe file, that the source is unchanged (compare bytes), and that the
  imported database exports the same text as the source (`assertDbContains`). Commit a small V1
  fixture, since libpwsafe only writes V2.
- CLI tests for `--create-db` and for `--change-password` refusing a V2 file.
- TUI tests: the import prompt and each of its choices, the read-only open, creating a database, and
  that the prefs point at the new file afterwards.
- The existing CLI and TUI tests switch to new-format fixtures.

### 4.10 Milestones

| # | Milestone | Depends on |
|---|---|---|
| D1 | `libncpwsafe`: format spec, create/open/save/close, password change, entries and meta API, locking, tests and fuzzing. Rename ncpwsafe's own `libncpwsafe` OBJECT target first (for example to `ncpwsafe_core`), so the targets don't clash. | — |
| D2 | ncpwsafe on the library: `FieldType`, `AccountDb` for both formats, V1/V2 read-only, create database (CLI and TUI), `--change-password`, `--export-db`, `--test-db`, `e2e-mkdb`, new default path. | D1 |
| D3 | `--import` in the CLI. | D2 |
| D4 | Import from the TUI. | D3 |
| D5 | Optional: `--export-db --format=pwsafe-v2`, for use with other Password Safe programs. | D2 |

---

## 5. Releases

Version 0.9.0 is released. Pushing a `v*` tag runs `.github/workflows/release.yml`, which builds,
tests and packages ncpwsafe for Linux (static except glibc) and Windows (static CRT), writes
`SHA256SUMS` and makes a draft GitHub release; `docs/release-process.md` has the steps. Left:

- **R5 (optional).** [Artifact attestations](https://docs.github.com/actions/security-for-github-actions/using-artifact-attestations)
  (`actions/attest-build-provenance`), so users can check that a package was built by the workflow
  from the tag: cheap to add, and it suits a password manager. Windows code signing (Q10). Distro
  packages (AUR, a Debian package).
- **R7. Test the packages users get.** Run the TUI tests against the packages downloaded from the
  draft release, so the checks cover the files users get and not only the build CI packaged them
  from. `test/e2e/e2elib.py` already takes the executable from `NCPWSAFE`, but the tests also need
  `E2E_MKDB` (the `e2e-mkdb` helper, built from source) and the values `test/e2e/CMakeLists.txt` sets
  (`NCPWSAFE_VERSION`, `NCPWSAFE_MAN_PAGE`), and are only run through CTest. Make them runnable from
  a source checkout with a downloaded executable (a script or a CMake option that points `NCPWSAFE`
  at it), on Linux and Windows, and add the step to `docs/release-process.md`.
- Release notes: say when a release changes behaviour or, before 1.0, the database format.

| # | Milestone | Depends on |
|---|---|---|
| R5 | Optional: attestations, Windows code signing, distro packages. | — |
| R7 | Run the TUI tests on their own against a release package downloaded from GitHub, Linux and Windows. | — |

---

## 6. Other work

Items from the old `TODO.md` that the features above don't cover. Items they do cover are listed
in §6.4.

### 6.1 Bugs

- Known bugs are GitHub issues labelled `bug` (see "Plans and bugs" in [`AGENTS.md`](../AGENTS.md)).
- Still to check: no crash when the terminal doesn't support UTF-8, on a system with no UTF-8 locale
  installed (where `SetUtf8CtypeLocale()` fails) and on a terminal that can't show UTF-8, such as the
  `TERM=linux` console. The wide-character ncurses libraries and the UTF-8 `LC_CTYPE` fallback should
  cover it, and the ASCII fallback in §2.5 the rest. Record what fails as a bug.

### 6.2 Features

#### Export selected accounts (X1)

`--export-db` writes every account to a plain-text file. Often only one or two accounts are needed,
and writing the rest to disk as plaintext is more exposure than the task needs. Add options to
`--export-db` that select accounts, and make the command show what it will write and ask first.

```
--export-db -o FILE [-a PATTERN]... [--uuid=UUID]... [-y]

-a,--account=PATTERN   Export the accounts that match PATTERN. May be repeated: an account
                       that matches any pattern is exported
-y,--yes               Don't ask for confirmation
```

Without `-a` or `--uuid`, `--export-db` works as it does now: every account, no prompt. `-y` is then
accepted and does nothing, so a script can pass it either way. `--force` still means "overwrite the
output file", and is separate from `-y`.

**Patterns.** A small glob, like a shell's file names, matched without regard to case:

| Pattern | Matches |
|---|---|
| `*` | any run of characters, including none, and including `/` |
| `?` | any one character |
| `\` | the next character literally, so `\*` is a star |

- The pattern has to match the whole name, not part of it: `bank` doesn't match `My bank`, `*bank*`
  does. Selecting by accident writes secrets to disk, so the default errs on the side of fewer
  accounts. (The search bar's substring match is for finding, not for exporting.)
- A pattern with no `/` is matched against the account's **title**. A pattern with a `/` is matched
  against `GROUP/TITLE`, where `GROUP` is the account's group exactly as stored. An account with no
  group is matched against its title alone. So `-a 'Chequing'` finds that title in any group, and
  `-a 'Banking/*'` finds everything in the group `Banking`.
- Case folding and character classes work on code points through ICU, which ncpwsafe already uses,
  so `É` matches `é`. There's no `fnmatch()` on Windows, so the matcher is our own: a pure function
  in `src/Glob.{h,cpp}` with no I/O, which keeps it easy to test.
- A malformed pattern (an unterminated `[`, a trailing `\`) is an error before the database is
  opened, not a pattern that matches nothing.
- Patterns are the shell's problem too: `*` and `[` need quoting on the command line. The man page
  says so, with an example.

**Confirmation.** After the database is read and the patterns are matched, and before anything is
written:

```
3 of 212 accounts match:
  Banking/Chequing
  Banking/Savings
  Email/Fastmail
Write them, with their passwords, to /tmp/out.csv? [y/N]
```

- The list shows the group and title only. It never shows a password, user name or notes, and an
  account is listed once even if several patterns match it.
- The answer comes from the terminal (`/dev/tty`, `CONIN$` on Windows), like the database password
  prompt, so redirecting stdout or stdin doesn't answer it. Only `y` or `Y` (or `yes`) means yes.
  Anything else, including Enter and end of input, is no.
- Without a terminal, and without `-y`, the command fails with a message saying to pass `-y`,
  rather than waiting for ever or guessing. With `-y` the list is still printed, to stderr, then the
  accounts are written.
- The list and prompt go to stderr, leaving stdout as it is.
- No account matches: print `No accounts match`, exit non-zero, and don't create the file. That holds
  with `-y` too. A pattern that matches nothing is more likely a typo than a request for an empty
  file.
- Answering no exits non-zero (`RC_FAILURE`) and creates no file. `--force` isn't checked until
  the answer is yes, so a no leaves an existing output file untouched.
- A `--uuid` that isn't in the database is an error that names the UUID, and nothing is written.

**Output.** The same CSV as `--export-db` writes today, with the matched accounts in database order.
The warning that the file holds unencrypted passwords stays.

- The writer doesn't quote fields: a password, title or note containing `"` or a line break makes a
  broken line. That's already true of a whole-database export, but it matters more here, where the
  point is to dump the account's password. Fix it in X1: double the quotes inside a field (RFC 4180),
  with a test of a password containing `"`, `,` and a newline.

**Memory.** Matching reads only the group and title. Selected records aren't copied: the command
iterates `AccountRecords` and writes the matches, so no second copy of the passwords is made.

**Code structure.**

- `src/Glob.{h,cpp}`: `bool GlobMatch(std::string_view pattern, std::string_view text)` and
  `bool GlobIsValid(std::string_view pattern)`.
- `ExportDbCommand` takes the patterns and UUIDs, and splits `Execute()` into `Select()` (returns the
  matching records, pure and unit-testable), the confirmation, and `Write()`. The confirmation reads
  through a function the tests can replace, next to the `Filesystem` and `Prefs` injection.
- `main.cpp`: the usual `options[]`, `ParseArgs`, `ValidateArgs`, `Usage`, `InputProgArgs`,
  `ProgArgs` and `DEFAULT_*` changes, plus `man/ncpwsafe.1.in`: the options, the pattern rules, the
  prompt and the exit status. `cli.man_page` fails until the options are documented.

**Testing.**

- Unit: `GlobMatch` (each metacharacter, escapes, case folding of non-ASCII, whole-name matching,
  `/` handling, empty pattern and empty text, a malformed pattern), `Select()` (title versus
  `GROUP/TITLE`, ungrouped accounts, several patterns, an account matched twice, a `--uuid`).
- CLI (`cli.export_selected`): a pattern selects the right rows and only them; `-y` skips the prompt;
  no match exits non-zero without creating the file; `--force` and an existing file; a pattern with a
  syntax error; a password containing `"` round-trips. The prompt tests use `start_on_terminal()` to
  answer `y`, `n` and an empty line, and are skipped on Windows (`e2elib.HAS_PTY`). A run without a
  terminal and without `-y` fails fast (`run_ncpwsafe()`).

| # | Milestone | Depends on |
|---|---|---|
| X1 | `Glob`, the selection options, the confirmation and `-y`, CSV quoting, man page and tests, as above. | — |

X1 needs nothing from the new format. The selection works on `AccountRecords`, so D2 carries it over
without change.

### 6.3 Backlog

- Move strings to a string resource file for i18n.
  - Check the library used by pwsafe-cli.
- YubiKey support. The new format's key slots (§4.4) leave room for it.

### 6.4 Covered by this plan

| Old `TODO.md` item | Where |
|---|---|
| Diceware passwords | §1, passphrase kind (P3) |
| Fix password policies | §1 (P2) |
| Save password policy to account entry | §1, account links (P6) |

## 7. Open questions

Settled questions are removed; their answers are written into the sections above.

- **Q9. Recovery file name.** Replace the database's extension (`accounts.ncpwsafe-tmp`), as first
  proposed, or append to the whole name (`accounts.dat.ncpwsafe-tmp`)? Replacing it makes two
  databases that differ only in extension share one recovery file, so one sign-off can overwrite the
  other's changes. Appending avoids that, and also makes it obvious which database a recovery file
  belongs to (§3.3).
- **Q10. Windows code signing.** Sign `ncpwsafe.exe`, so SmartScreen doesn't warn on first run?
  It needs a certificate (a yearly cost, or a free signing service for open-source projects such as
  SignPath) and a secret in the workflow. Unsigned is fine for now (R5, §5).

## 8. Suggested order

1. **D1 → D4** (new format, library, import): the data store everything else builds on.
2. **C1**, **P2 → P4** (configuration files, templates and CLI): the CLI half of templates without UI
   work.
3. **U-11** (message boxes) and the rest of **U-6** (help scrolling, navigation keys), then **U-16**
   (consistent keys) and **U-17** (show password), which touch the same windows.
4. **P5, P6**: the template picker and account links, built on the theme.
5. **U-7/U-8** (search and navigation), then the remaining U items, S2, S3, S4 and D5.
6. **X1** (export selected accounts), **R5** and **R7** can be done at any point: they don't depend
   on the other work.
