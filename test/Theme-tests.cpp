/* Copyright 2026 Ian Boisvert */
#include <gtest/gtest.h>
#include "Theme.h"

using Mode = Theme::Mode;

static const Role ALL_ROLES[] = {
    Role::NORMAL, Role::TITLE, Role::HEADING, Role::LABEL, Role::FIELD, Role::FIELD_FOCUS, Role::SELECTION,
    Role::SECRET, Role::MUTED, Role::KEY, Role::KEY_DESC, Role::ERROR, Role::WARNING, Role::SUCCESS,
};

TEST(ThemeTest, SelectModeUsesColourWhenAvailable)
{
    EXPECT_EQ(Mode::COLOUR, Theme::SelectMode(true, nullptr, ""));
    EXPECT_EQ(Mode::COLOUR, Theme::SelectMode(true, nullptr, "default"));
    EXPECT_EQ(Mode::MONO, Theme::SelectMode(false, nullptr, ""));
}

TEST(ThemeTest, SelectModeHonoursNoColor)
{
    EXPECT_EQ(Mode::MONO, Theme::SelectMode(true, "1", ""));
    EXPECT_EQ(Mode::MONO, Theme::SelectMode(true, "anything", ""));
    // https://no-color.org: an empty value doesn't turn colour off
    EXPECT_EQ(Mode::COLOUR, Theme::SelectMode(true, "", ""));
}

TEST(ThemeTest, SelectModeHonoursMonoPref)
{
    EXPECT_EQ(Mode::MONO, Theme::SelectMode(true, nullptr, Theme::THEME_MONO));
}

TEST(ThemeTest, MonoUsesNoColour)
{
    for (Role role : ALL_ROLES)
    {
        EXPECT_EQ(0u, Theme::AttrFor(role, Mode::MONO) & A_COLOR) << static_cast<int>(role);
    }
}

TEST(ThemeTest, ColourIsNeverTheOnlyCue)
{
    for (Role role : ALL_ROLES)
    {
        if (role == Role::NORMAL || role == Role::KEY_DESC)
            continue;
        attr_t attrs = Theme::AttrFor(role, Mode::COLOUR);
        EXPECT_NE(0u, attrs & ~A_COLOR) << static_cast<int>(role);
    }
}

TEST(ThemeTest, SelectionIsReverseVideo)
{
    // Monochrome terminals, and the TUI tests, rely on it
    EXPECT_NE(0u, Theme::AttrFor(Role::SELECTION, Mode::MONO) & A_REVERSE);
    EXPECT_NE(0u, Theme::AttrFor(Role::SELECTION, Mode::COLOUR) & A_REVERSE);
}

// Many terminals draw bold black as dark grey, which could hardly be read: the focused field
// was bold black on yellow (#38)
TEST(ThemeTest, NoBoldBlackText)
{
    for (Role role : ALL_ROLES)
    {
        const attr_t attrs = Theme::AttrFor(role, Mode::COLOUR);
        // In reverse video the text has the background's colour, often the terminal's own
        if ((attrs & A_BOLD) == 0 || (attrs & A_REVERSE) != 0 || PAIR_NUMBER(attrs) == 0)
            continue;
        short fg = 0, bg = 0;
        Theme::PairColours(static_cast<short>(PAIR_NUMBER(attrs)), fg, bg);
        EXPECT_NE(COLOR_BLACK, fg) << static_cast<int>(role);
    }
}

// Many palettes draw yellow as dark orange or brown, which made the focused field hard to read (#38)
TEST(ThemeTest, FocusedFieldIsNotOnYellow)
{
    const attr_t attrs = Theme::AttrFor(Role::FIELD_FOCUS, Mode::COLOUR);
    short fg = 0, bg = 0;
    Theme::PairColours(static_cast<short>(PAIR_NUMBER(attrs)), fg, bg);
    EXPECT_NE(COLOR_YELLOW, bg);
    EXPECT_NE(-1, bg);  // Its own background, to stand out from the other fields
}

TEST(ThemeTest, SymbolsHaveAsciiForms)
{
    for (Symbol symbol : {Symbol::EXPANDED, Symbol::COLLAPSED, Symbol::ELLIPSIS, Symbol::CHECK, Symbol::SEPARATOR, Symbol::BULLET})
    {
        const std::string ascii = Theme::SymbolFor(symbol, false);
        EXPECT_EQ(1u, ascii.size());
        EXPECT_LT(static_cast<unsigned char>(ascii[0]), 0x80);
        EXPECT_NE(ascii, Theme::SymbolFor(symbol, true));
    }
    EXPECT_STREQ("\u25be", Theme::SymbolFor(Symbol::EXPANDED, true));
}

TEST(ThemeTest, HeadingStandsOutWithoutColour)
{
    attr_t attrs = Theme::AttrFor(Role::HEADING, Mode::MONO);
    EXPECT_NE(0u, attrs & A_BOLD);
    EXPECT_NE(0u, attrs & A_UNDERLINE);
}
