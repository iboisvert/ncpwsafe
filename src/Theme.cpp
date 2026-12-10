/* Copyright 2026 Ian Boisvert */
#include "Theme.h"
#include <cstdlib>
#include "Utils.h"

// Colour pairs. Only the 8 basic colours are used, over the terminal's background
constexpr short PAIR_TITLE = 1;   // White on blue
constexpr short PAIR_CYAN = 2;    // Headings, the selection (in reverse video)
constexpr short PAIR_FOCUS = 3;   // White on blue
constexpr short PAIR_GREEN = 4;   // Secrets, success
constexpr short PAIR_RED = 5;     // Errors
constexpr short PAIR_YELLOW = 6;  // Warnings
constexpr short PAIR_LAST = PAIR_YELLOW;

Theme::Mode Theme::SelectMode(bool has_colors, const char *no_color, const std::string &theme_pref)
{
    if (!has_colors || (no_color != nullptr && *no_color != '\0') || theme_pref == THEME_MONO)
    {
        return Mode::MONO;
    }
    return Mode::COLOUR;
}

attr_t Theme::AttrFor(Role role, Mode mode, Terminal terminal)
{
    attr_t attrs = BaseAttrFor(role, mode);
    if (terminal == Terminal::WINDOWS_CONSOLE)
    {
        // Dim would draw a grey bar behind the text, and bold would turn the black text
        // of reverse video dark grey, which can hardly be read on the selection's cyan
        attrs &= ~A_DIM;
        if ((attrs & A_REVERSE) != 0)
        {
            attrs &= ~A_BOLD;
        }
    }
    return attrs;
}

attr_t Theme::BaseAttrFor(Role role, Mode mode)
{
    const bool colour = mode == Mode::COLOUR;
    switch (role)
    {
    case Role::NORMAL:
        return A_NORMAL;
    case Role::TITLE:
        return colour ? COLOR_PAIR(PAIR_TITLE) | A_BOLD : A_BOLD | A_REVERSE;
    case Role::HEADING:
        return colour ? COLOR_PAIR(PAIR_CYAN) | A_BOLD : A_BOLD | A_UNDERLINE;
    case Role::LABEL:
        return A_DIM;
    case Role::FIELD:
        return A_UNDERLINE;
    case Role::FIELD_FOCUS:
        // Not black on yellow: many terminals draw bold black as dark grey, and many palettes
        // draw yellow as dark orange or brown
        return colour ? COLOR_PAIR(PAIR_FOCUS) | A_BOLD : A_REVERSE;
    case Role::SELECTION:
        // Always reverse video, which is also how the TUI tests find the selection
        return colour ? COLOR_PAIR(PAIR_CYAN) | A_REVERSE | A_BOLD : A_REVERSE;
    case Role::SECRET:
        return colour ? COLOR_PAIR(PAIR_GREEN) | A_BOLD : A_BOLD;
    case Role::MUTED:
        return A_DIM;
    case Role::KEY:
        return A_REVERSE | A_BOLD;
    case Role::KEY_DESC:
        return A_NORMAL;
    case Role::ERROR:
        return colour ? COLOR_PAIR(PAIR_RED) | A_BOLD : A_BOLD;
    case Role::WARNING:
        return colour ? COLOR_PAIR(PAIR_YELLOW) | A_BOLD : A_BOLD;
    case Role::SUCCESS:
        return colour ? COLOR_PAIR(PAIR_GREEN) | A_BOLD : A_BOLD;
    }
    return A_NORMAL;
}

const char *Theme::SymbolFor(Symbol symbol, bool unicode)
{
    switch (symbol)
    {
    case Symbol::EXPANDED:
        return unicode ? "\u25be" : "v";  // ▾
    case Symbol::COLLAPSED:
        return unicode ? "\u25b8" : ">";  // ▸
    case Symbol::ELLIPSIS:
        return unicode ? "\u2026" : "~";  // …
    case Symbol::CHECK:
        return unicode ? "\u2713" : "*";  // ✓
    case Symbol::SEPARATOR:
        return unicode ? "\u203a" : ">";  // ›
    case Symbol::BULLET:
        return unicode ? "\u2022" : "*";  // •
    }
    return "?";
}

void Theme::Init(const std::string &theme_pref)
{
    unicode_ = IsUtf8Ctype();
    mode_ = SelectMode(has_colors(), std::getenv("NO_COLOR"), theme_pref);
    if (mode_ != Mode::COLOUR)
    {
        return;
    }
    if (start_color() == ERR)
    {
        mode_ = Mode::MONO;
        return;
    }
    // -1 is the terminal's own background, so the theme works on light and dark backgrounds
    const bool default_colors = use_default_colors() == CURSES_OK;
    for (short pair = PAIR_TITLE; pair <= PAIR_LAST; ++pair)
    {
        short fg = 0, bg = 0;
        PairColours(pair, fg, bg);
        init_pair(pair, fg, bg < 0 && !default_colors ? static_cast<short>(COLOR_BLACK) : bg);
    }
}

void Theme::PairColours(short pair, short &fg, short &bg)
{
    bg = -1;
    switch (pair)
    {
    case PAIR_TITLE:
    case PAIR_FOCUS:
        fg = COLOR_WHITE;
        bg = COLOR_BLUE;
        return;
    case PAIR_CYAN:
        fg = COLOR_CYAN;
        return;
    case PAIR_GREEN:
        fg = COLOR_GREEN;
        return;
    case PAIR_RED:
        fg = COLOR_RED;
        return;
    case PAIR_YELLOW:
        fg = COLOR_YELLOW;
        return;
    default:
        fg = -1;
        return;
    }
}
