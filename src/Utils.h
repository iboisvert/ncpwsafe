/* Copyright 2022 Ian Boisvert */
#pragma once

#include "libncurses.h"
#include <algorithm>
#include <array>
#include <iterator>
#include <cassert>
#include <string>
#include <string_view>
#include <vector>

constexpr char KEY_ESC = 0x1B;
inline constexpr char KEY_CTRL(char c)
{
    return static_cast<char>(c & 0x1f);
}

/**
 * `text` with each character that isn't printable in the `LC_CTYPE` locale, or isn't
 * valid in its character set, replaced by '?'. An empty `text` gives "?".
 */
std::string PrintableText(const char *text);

/** Returned by `ReadKey()` for a character that isn't ASCII */
constexpr int KEY_WIDE_CHAR = KEY_MAX + 1;

/**
 * Returned by `ReadKey()` for `Alt` and a printable ASCII character, e.g. `KEY_ALT('w')` for
 * `Alt-W`, which is shown as `M-W`. Letters are in lower case: `Alt-Shift-W` is `Alt-W` too.
 */
inline constexpr int KEY_ALT(char c)
{
    // Past KEY_WIDE_CHAR, and past the requests of the form and menu drivers (up to
    // MAX_COMMAND), which would take these keys for requests
    return KEY_MAX + 0x100 + ((c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c);
}

/**
 * Read a key from `win` with `wget_wch()`, so a non-ASCII (multibyte) character is read
 * whole rather than byte by byte. Every modal loop reads its keys with this function.
 *
 * Terminals send `Alt` and a key as `Esc` followed by the key, so an `Esc` that is followed
 * at once by a printable ASCII character is returned as `KEY_ALT()` of the character. An
 * `Esc` on its own is returned as `KEY_ESC`.
 *
 * If an idle timer is set (`SetKeyIdleTimer()`, see AutoSignOff.h), each key except
 * `KEY_RESIZE` restarts it, and when it expires `ReadKey()` throws `AutoSignOff`.
 * On Windows, where ncurses' console driver never returns `KEY_RESIZE`, it checks the size
 * of the console while waiting, and resizes the screen and returns `KEY_RESIZE` when the size
 * changes.
 * While waiting, the window's input timeout (`wtimeout()`) is changed; it is blocking again
 * when `ReadKey()` returns.
 * @param[out] wch The character, if `KEY_WIDE_CHAR` is returned
 * @returns A function key or ASCII character as `wgetch()` returns it, `KEY_ALT()` of a
 * character, `KEY_WIDE_CHAR` for any other character, or `ERR`
 * @throws AutoSignOff when the idle timer expires
 */
int ReadKey(WINDOW *win, wchar_t &wch);

/** `ReadKey()` for windows that only need function keys and ASCII characters */
inline int ReadKey(WINDOW *win)
{
    wchar_t wch = 0;
    return ReadKey(win, wch);
}

/**
 * The text of a curses field, without the spaces that pad it.
 * Use it instead of `field_buffer()`, which returns a copy that ncurses keeps and later
 * frees as it is: this zeroes that copy. Callers should `ZeroString()` the result if it
 * holds a secret
 */
std::string FieldText(const FIELD *field);

/**
 * Clear the text of curses fields, and the copies that ncurses keeps of it.
 * Call before `free_field()`, which frees them as they are
 * @param fields A null-terminated array of curses `FIELD`s
 */
void ZeroFieldsBuffer(FIELD **fields);

/**
 * Whether the curses field has all the options `opts` (`O_PUBLIC`, ...).
 * Use it instead of `field_opts(field) & O_PUBLIC`: recent ncurses define the `O_*`
 * options as unsigned, and `Field_Options` is an `int`.
 */
inline bool HasFieldOpts(const FIELD *field, Field_Options opts)
{
    return (field_opts(field) & opts) == opts;
}

void ZeroMemory(void *p, size_t len);

/** Overwrite the contents of `str` with zeros, then clear it */
void ZeroString(std::string &str);

/**
 * Read a password from the first line of the file `pathname`.
 * A trailing line ending (LF or CR LF) is removed.
 * @returns `false` if the file can't be read, with `errno` set
 */
bool ReadPasswordFile(const std::string &pathname, std::string &password);

constexpr std::array<char, 5> WS{'\0', ' ', '\n', '\r', '\t'};
template <typename It>
inline It rtrim(It begin, It end)
{
    typedef typename std::iterator_traits<It>::value_type value_type;
    value_type c;
    while (end > begin)
    {
        c = *--end;
        if (c)
        {
            if (std::none_of(WS.begin(), WS.end(), [c](typename decltype(WS)::value_type ws)
                             { return (int)c == (int)ws; }))
            {
                break;
            }
            *end = 0;
        }
    }

    return begin;
}

inline std::string &rtrim(std::string &str)
{
    str.erase(std::find_if(str.rbegin(), str.rend(), [](char ch) {
        return std::none_of(WS.begin(), WS.end(), [&ch](char ws) { 
            return (int)ch == (int)ws; 
        });
    }).base(), str.end());
    return str;
}

/**
 * Set the character type locale (`LC_CTYPE`) to the user's locale if its character set is
 * UTF-8, otherwise to a UTF-8 locale such as C.UTF-8.
 *
 * Account text is UTF-8. ncurses needs a UTF-8 character set to show it, and to edit it
 * in a form without changing it.
 * @returns `false` if no UTF-8 locale is available, `LC_CTYPE` is then the user's locale
 */
bool SetUtf8CtypeLocale();

/**
 * The user's home directory: `USERPROFILE` on Windows, `HOME` elsewhere.
 *
 * @returns The directory, or an empty string if it isn't set
 */
std::string HomeDir();

/**
 * The directory for ncpwsafe's per-user data, such as its preferences:
 * `win32::RoamingAppDataDir()/ncpwsafe` on Windows, `HomeDir()/.config/ncpwsafe` elsewhere.
 */
std::string UserAppDataDir();

/**
 * Number of characters (code points) in UTF-8 text. A character is assumed to
 * take one column on the terminal, which isn't so for wide (e.g. CJK) characters.
 */
size_t Utf8Length(std::string_view text);

/**
 * Number of terminal columns that text takes in the `LC_CTYPE` locale,
 * e.g. 2 for each CJK character. Characters that can't be converted or
 * printed count as one column, as `PrintableText()` shows them as `?`.
 */
int DisplayWidth(std::string_view text);

/**
 * `text` cut to at most `width` columns (see `DisplayWidth()`).
 * If it is cut, it ends with `ellipsis`, which counts in the width.
 */
std::string FitText(std::string_view text, int width, const char *ellipsis);

/** `true` if the character set of the `LC_CTYPE` locale is UTF-8 */
bool IsUtf8Ctype();

/**
 * Wrap text into lines of at most `width` characters (see `Utf8Length`).
 * Lines are broken at newlines and between words, and a word longer than
 * `width` (e.g. a long pathname) is broken across lines.
 * A newline at the end of `text` doesn't start another line.
 */
std::vector<std::string> WrapText(const std::string &text, size_t width);
