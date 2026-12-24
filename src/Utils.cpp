/* Copyright 2022 Ian Boisvert */
#include "config.h"
#include "Utils.h"
#include "AutoSignOff.h"
#include "Win32.h"
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <clocale>
#include <cwchar>
#include <cwctype>
#include <algorithm>
#include <chrono>
#include <initializer_list>
#ifdef HAVE_LANGINFO_H
#include <langinfo.h>
#include <strings.h>
#endif

// Prevent memset from being optimized out
typedef void *(*memset_func)(void *, int, size_t);
volatile memset_func fmemset = memset;

void ZeroMemory(void *p, size_t len)
{
    fmemset(p, 0, len);
}

void ZeroString(std::string &str)
{
    ZeroMemory(str.data(), str.size());
    str.clear();
}

bool ReadPasswordFile(const std::string &pathname, std::string &password)
{
    std::FILE *f = std::fopen(pathname.c_str(), "rb");
    if (f == nullptr)
    {
        return false;
    }
    // Unbuffered, so that no copy of the password is left in a stdio buffer
    std::setvbuf(f, nullptr, _IONBF, 0);

    std::string result;
    // Most passwords fit without reallocating, which would leave copies on the heap
    result.reserve(256);
    char buf[256];
    bool eol = false;
    // Don't read again after the end of the file or an error: a stream isn't defined for that
    while (!eol && !std::feof(f))
    {
        size_t n = std::fread(buf, 1, sizeof(buf), f);
        if (std::ferror(f))
        {
            break;
        }
        if (const char *nl = static_cast<const char *>(std::memchr(buf, '\n', n)))
        {
            n = static_cast<size_t>(nl - buf);
            eol = true;
        }
        result.append(buf, n);
    }
    ZeroMemory(buf, sizeof(buf));

    bool ok = !std::ferror(f);
    int saved_errno = errno;
    std::fclose(f);

    if (ok)
    {
        if (!result.empty() && result.back() == '\r')
        {
            result.pop_back();
        }
        password.swap(result);
    }
    ZeroString(result);
    errno = saved_errno;
    return ok;
}

std::string FieldText(const FIELD *field)
{
    char *buf = field_buffer(field, 0);
    if (buf == nullptr)
    {
        return {};
    }
    const size_t len = strlen(buf);
    std::string text(buf, len);
    ZeroMemory(buf, len);
    return rtrim(text);
}

void ZeroFieldsBuffer(FIELD **fields)
{
    for (FIELD *field = *fields; field != nullptr; ++fields, field = *fields)
    {
        // The multibyte copy of the text that ncurses made last
        if (char *buf = field_buffer(field, 0))
        {
            ZeroMemory(buf, strlen(buf));
        }
        // The field's own buffer, and the windows that ncurses copies the text through
        set_field_buffer(field, 0, "");
    }
}

/** The user's home directory */
std::string HomeDir()
{
#ifdef _WIN32
    const char *home = getenv("USERPROFILE");
#else
    const char *home = getenv("HOME");
#endif
    return home ? home : "";
}

/** The directory for ncpwsafe's per-user data */
std::string UserAppDataDir()
{
#ifdef _WIN32
    return win32::RoamingAppDataDir() + "/ncpwsafe";
#else
    return HomeDir() + "/.config/ncpwsafe";
#endif
}

size_t Utf8Length(std::string_view text)
{
    // Count the bytes that aren't UTF-8 continuation bytes
    return static_cast<size_t>(
        std::count_if(text.begin(), text.end(), [](char c) { return (c & 0xC0) != 0x80; }));
}

int DisplayWidth(std::string_view text)
{
    int width = 0;
    std::mbstate_t state{};
    const char *p = text.data(), *end = text.data() + text.size();
    while (p < end)
    {
        wchar_t wc = 0;
        size_t n = std::mbrtowc(&wc, p, static_cast<size_t>(end - p), &state);
        if (n == static_cast<size_t>(-1) || n == static_cast<size_t>(-2))
        {
            // Not valid in this locale: one column, skip one byte
            state = std::mbstate_t{};
            ++width;
            ++p;
            continue;
        }
        if (n == 0)
            n = 1;
#ifdef _WIN32
        // MSVC has no wcwidth()
        int w = 1;
#else
        int w = wcwidth(wc);
#endif
        width += w < 0 ? 1 : w;
        p += n;
    }
    return width;
}

std::string FitText(std::string_view text, int width, const char *ellipsis)
{
    if (width <= 0)
        return std::string();
    if (DisplayWidth(text) <= width)
        return std::string(text);

    const int ellipsis_width = DisplayWidth(ellipsis);
    const int avail = std::max(0, width - ellipsis_width);
    int used = 0;
    std::mbstate_t state{};
    const char *p = text.data(), *end = text.data() + text.size();
    while (p < end)
    {
        wchar_t wc = 0;
        size_t n = std::mbrtowc(&wc, p, static_cast<size_t>(end - p), &state);
        int w = 1;
        if (n == static_cast<size_t>(-1) || n == static_cast<size_t>(-2))
        {
            state = std::mbstate_t{};
            n = 1;
        }
        else
        {
            if (n == 0)
                n = 1;
#ifndef _WIN32
            w = std::max(0, wcwidth(wc));
#endif
        }
        if (used + w > avail)
            break;
        used += w;
        p += n;
    }
    // NOLINTNEXTLINE(bugprone-suspicious-stringview-data-usage)
    std::string result(text.data(), static_cast<size_t>(p - text.data()));
    if (ellipsis_width <= width)
        result.append(ellipsis);
    return result;
}

/** Number of bytes in the first `n` characters of UTF-8 text */
static size_t Utf8PrefixBytes(std::string_view text, size_t n)
{
    size_t pos = 0;
    while (pos < text.size() && n > 0)
    {
        ++pos;
        while (pos < text.size() && (text[pos] & 0xC0) == 0x80) ++pos;
        --n;
    }
    return pos;
}

static void WrapParagraph(std::string_view para, size_t width, std::vector<std::string> &lines)
{
    const size_t first_line = lines.size();
    std::string line;
    size_t line_len = 0;
    size_t pos = 0;
    while (pos <= para.size())
    {
        size_t end = std::min(para.find(' ', pos), para.size());
        std::string_view word = para.substr(pos, end - pos);
        pos = end + 1;

        size_t word_len = Utf8Length(word);
        if (line_len > 0 && line_len + 1 + word_len > width)
        {
            lines.push_back(std::move(line));
            line.clear();
            line_len = 0;
        }
        if (line_len > 0)
        {
            line += ' ';
            ++line_len;
        }
        // Only a word longer than a whole line is broken
        while (word_len > width - line_len)
        {
            size_t n = width - line_len;
            size_t nbytes = Utf8PrefixBytes(word, n);
            line.append(word.substr(0, nbytes));
            lines.push_back(std::move(line));
            line.clear();
            line_len = 0;
            word.remove_prefix(nbytes);
            word_len -= n;
        }
        line.append(word);
        line_len += word_len;
    }
    if (line_len > 0 || lines.size() == first_line)
    {
        lines.push_back(std::move(line));
    }
}

std::vector<std::string> WrapText(const std::string &text, size_t width)
{
    width = std::max<size_t>(width, 1);
    std::vector<std::string> lines;
    std::string_view rest{text};
    while (!rest.empty())
    {
        size_t nl = rest.find('\n');
        WrapParagraph(rest.substr(0, nl), width, lines);
        if (nl == std::string_view::npos) break;
        rest.remove_prefix(nl + 1);
    }
    return lines;
}

bool IsUtf8Ctype()
{
#ifdef HAVE_LANGINFO_H
    const char *codeset = nl_langinfo(CODESET);
    return codeset && (strcasecmp(codeset, "UTF-8") == 0 || strcasecmp(codeset, "utf8") == 0);
#else
    // e.g. the UCRT ".UTF-8" locale on Windows
    return MB_CUR_MAX > 1;
#endif
}

bool SetUtf8CtypeLocale()
{
    if (setlocale(LC_CTYPE, "") != nullptr && IsUtf8Ctype())
    {
        return true;
    }
    for (const char *name : {"C.UTF-8", "C.utf8", "en_US.UTF-8", "en_US.utf8"})
    {
        if (setlocale(LC_CTYPE, name) != nullptr && IsUtf8Ctype())
        {
            return true;
        }
    }
    setlocale(LC_CTYPE, "");
    return false;
}

#ifdef _WIN32
/** How often `WaitForKey()` checks the size of the console on Windows */
static constexpr int RESIZE_CHECK_MS = 200;

/**
 * ncurses' Windows console driver never returns `KEY_RESIZE`: it doesn't ask for the
 * console's resize events. So check the size of the console window, and if it has changed
 * since the last check, and isn't the size of the screen already, resize the screen to it.
 * @returns `true` if the screen was resized
 */
static bool ResizedConsole()
{
    static int last_rows = -1, last_cols = -1;
    int rows = 0, cols = 0;
    if (!win32::ConsoleWindowSize(rows, cols) || (rows == last_rows && cols == last_cols))
    {
        return false;
    }
    last_rows = rows;
    last_cols = cols;
    if (rows == LINES && cols == COLS)
    {
        return false;
    }
    return resize_term(rows, cols) == CURSES_OK;
}
#endif

/** Milliseconds of a steady clock, for `WaitForKey()` without an idle timer */
static int64_t SteadyNowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

/**
 * `wget_wch()`, but if an idle timer is set, wait in steps of at most a second so that
 * the timer is checked, and throw `AutoSignOff` when it expires. On Windows, wait in
 * shorter steps, to check the size of the console, and return `KEY_RESIZE` when it changes.
 */
static int WaitForKey(WINDOW *win, wint_t &key)
{
    IdleTimer *timer = GetKeyIdleTimer();
    const bool timed = timer != nullptr && timer->Enabled() && win != nullptr;
#ifdef _WIN32
    const bool check_size = win != nullptr;
#else
    const bool check_size = false;
#endif
    if (!timed && !check_size)
    {
        return wget_wch(win, &key);
    }
    for (;;)
    {
        if (timed && timer->Expired())
        {
            wtimeout(win, -1);
            throw AutoSignOff();
        }
        int wait_ms = timed ? static_cast<int>(std::min<int64_t>(std::max<int64_t>(timer->RemainingMs(), 1), 1000))
                            : 1000;
#ifdef _WIN32
        wait_ms = std::min(wait_ms, RESIZE_CHECK_MS);
#endif
        const int64_t start = timed ? timer->Now() : SteadyNowMs();
        wtimeout(win, wait_ms);
        const int rc = wget_wch(win, &key);
        wtimeout(win, -1);
        if (rc != ERR)
        {
            if (timed && !(rc == KEY_CODE_YES && key == KEY_RESIZE))
            {
                // A key was pressed. Resizing the terminal doesn't count as input
                timer->Touch();
            }
            return rc;
        }
#ifdef _WIN32
        if (ResizedConsole())
        {
            key = KEY_RESIZE;
            return KEY_CODE_YES;
        }
#endif
        const int64_t elapsed = (timed ? timer->Now() : SteadyNowMs()) - start;
        if (elapsed < wait_ms / 2 && !(timed && timer->Expired()))
        {
            // ERR long before the timeout: an error, not a timeout. Return it, as
            // without a timer, rather than calling wget_wch() again at once forever
            return ERR;
        }
    }
}

/**
 * After an `Esc`, the key that the terminal sent with it, if any: `Alt` and a key comes as
 * `Esc` and the key. With the keypad on, ncurses has already waited `ESCDELAY` for a key after
 * the `Esc` (it might have started an escape sequence), so a key sent with it is already read
 * and this doesn't wait. Any other key is put back, to be read next.
 * @returns `KEY_ALT()` of the key, or `KEY_ESC`
 */
static int EscOrAltKey(WINDOW *win)
{
    wint_t next = 0;
    wtimeout(win, 0);
    const int rc = wget_wch(win, &next);
    wtimeout(win, -1);
    if (rc == CURSES_OK && next >= ' ' && next < 0x7f)
    {
        return KEY_ALT(static_cast<char>(next));
    }
    if (rc == KEY_CODE_YES)
    {
        ungetch(static_cast<int>(next));
    }
    else if (rc == CURSES_OK)
    {
        unget_wch(static_cast<wchar_t>(next));
    }
    return KEY_ESC;
}

int ReadKey(WINDOW *win, wchar_t &wch)
{
    wint_t key = 0;
    int rc = WaitForKey(win, key);
    if (rc == KEY_CODE_YES)
    {
        return static_cast<int>(key);
    }
    if (rc == CURSES_OK && key == static_cast<wint_t>(KEY_ESC) && win != nullptr)
    {
        return EscOrAltKey(win);
    }
    if (rc == CURSES_OK)
    {
        if (key < 0x80)
        {
            return static_cast<int>(key);
        }
        wch = static_cast<wchar_t>(key);
        return KEY_WIDE_CHAR;
    }
    return ERR;
}

std::string PrintableText(const char *text)
{
    std::string printable;
    std::mbstate_t state{};
    const char *p = text, *end = text + strlen(text);
    while (p < end)
    {
        wchar_t wc = 0;
        size_t n = std::mbrtowc(&wc, p, static_cast<size_t>(end - p), &state);
        if (n == static_cast<size_t>(-1) || n == static_cast<size_t>(-2) || n == 0)
        {
            // Not a character of this character set: replace the byte, and any UTF-8
            // continuation bytes after it, which would be the rest of the character
            printable += '?';
            state = std::mbstate_t{};
            ++p;
            while (p < end && (*p & 0xC0) == 0x80) ++p;
            continue;
        }
        if (std::iswprint(static_cast<wint_t>(wc)))
        {
            printable.append(p, n);
        }
        else
        {
            printable += '?';
        }
        p += n;
    }
    return printable.empty() ? std::string("?") : printable;
}
