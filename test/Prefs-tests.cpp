/* Copyright 2026 Ian Boisvert */
#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <string>
#include "Prefs.h"

namespace
{
class PrefsTest : public testing::Test
{
    std::filesystem::path dir_;
    std::filesystem::path file_;

protected:
    /** The preferences file each test reads, in a directory of its own */
    const std::filesystem::path &File() const
    {
        return file_;
    }

    void SetUp() override
    {
        const auto *info = testing::UnitTest::GetInstance()->current_test_info();
        dir_ = std::filesystem::temp_directory_path() / (std::string("ncpwsafe-PrefsTest-") + info->name());
        std::filesystem::remove_all(dir_);
        std::filesystem::create_directories(dir_);
        file_ = dir_ / "ncpwsafe.ini";
    }

    void TearDown() override
    {
        std::error_code ec;
        std::filesystem::remove_all(dir_, ec);
    }

    void WriteFile(const std::string &text)
    {
        std::ofstream(file_) << text;
    }
};
}  // namespace

// A comment or a section used to abort a Debug build (an assert that every node is a key),
// and a Release build read them as preferences
TEST_F(PrefsTest, ReadsOnlyKeysOutsideSections)
{
    WriteFile(
        "# a comment\n"
        "; another comment\n"
        "\n"
        "backup-count = 2 ; inline comment\n"
        "#theme = mono\n"
        "auto-sign-off = 10m\n"
        "\n"
        "[theme]\n"
        "heading = bold\n"
        "backup-before-save = false\n");
    Prefs prefs;
    ASSERT_TRUE(prefs.ReadPrefs(File().string()));

    EXPECT_EQ("2", prefs.Get<std::string>(Prefs::BACKUP_COUNT, ""));
    EXPECT_EQ("10m", prefs.Get<std::string>(Prefs::AUTO_SIGN_OFF, ""));
    // A disabled (commented out) key isn't read
    EXPECT_FALSE(prefs.HasPref(Prefs::THEME));
    // Keys in a section aren't preferences, even with the name of one: the default is kept
    EXPECT_FALSE(prefs.HasPref("heading"));
    EXPECT_TRUE(prefs.Get<bool>(Prefs::BACKUP_BEFORE_SAVE, false));
    // Neither comments nor section names become preferences
    EXPECT_FALSE(prefs.HasPref("# a comment"));
    EXPECT_FALSE(prefs.HasPref("a comment"));
    EXPECT_FALSE(prefs.HasPref("inline comment"));
}

TEST_F(PrefsTest, KeysAfterASectionAreInIt)
{
    WriteFile(
        "[template.bank]\n"
        "theme = mono\n");
    Prefs prefs;
    ASSERT_TRUE(prefs.ReadPrefs(File().string()));
    EXPECT_FALSE(prefs.HasPref(Prefs::THEME));
}
