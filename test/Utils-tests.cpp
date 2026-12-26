/* Copyright 2023 Ian Boisvert */
#include <string>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <clocale>
#include <filesystem>
#include <optional>
#include <random>
#include <system_error>
#ifndef _WIN32
#include <langinfo.h>
#endif
#include <gtest/gtest.h>
#include "TestUtils.h"
#include "Utils.h"


TEST(UtilTest, HomeDir)
{
#ifdef _WIN32
    const char *var = "USERPROFILE";
#else
    const char *var = "HOME";
#endif
    const char *home = std::getenv(var);
    std::string saved = home ? home : "";
    SetEnv(var, "/home/someone");
    EXPECT_EQ("/home/someone", HomeDir());
    SetEnv(var, saved.c_str());
}

TEST(UtilTest, UserAppDataDir)
{
#ifdef _WIN32
    const char *var = "APPDATA";
    const char *expected = "C:\\Users\\someone\\AppData\\Roaming/ncpwsafe";
#else
    const char *var = "HOME";
    const char *expected = "/home/someone/.config/ncpwsafe";
#endif
    const char *value = std::getenv(var);
    std::string saved = value ? value : "";
#ifdef _WIN32
    SetEnv(var, "C:\\Users\\someone\\AppData\\Roaming");
#else
    SetEnv(var, "/home/someone");
#endif
    EXPECT_EQ(expected, UserAppDataDir());
    SetEnv(var, saved.c_str());
}

TEST(UtilTest, TestRtrim)
{
    {
        char buf[] = "";
        char *result = rtrim(buf, buf);
        ASSERT_STREQ("", result);
    }
    {
        char buf[] = "";
        char *result = rtrim(buf, buf+1);
        ASSERT_STREQ("", result);
    }
    {
        char buf[] = "  ";
        char *result = rtrim(buf, buf+sizeof(buf));
        ASSERT_STREQ("", result);
    }
    {
        char buf[] = "abc  ";
        char *result = rtrim(buf, buf+sizeof(buf));
        ASSERT_STREQ("abc", result);
    }
    {
        std::string buf{"/workspaces/libpwsafe/test/data/test-v1.dat                "};
        rtrim(buf.begin(), buf.end());
        ASSERT_STREQ("/workspaces/libpwsafe/test/data/test-v1.dat", buf.c_str());
        ASSERT_EQ(43, strlen(buf.c_str()));
        // std::string length is not correct if rtrim is used on iterators
        ASSERT_NE(43, buf.length()); // NOLINT(clang-analyzer-unix.Stream)
    }
    {
        std::string buf{"/workspaces/libpwsafe/test/data/test-v1.dat                "};
        rtrim(buf);
        ASSERT_STREQ("/workspaces/libpwsafe/test/data/test-v1.dat", buf.c_str());
        ASSERT_EQ(43, strlen(buf.c_str()));
        ASSERT_EQ(43, buf.length());
    }
    {
        char buf[] = " two words \t\n  ";
        char *result = rtrim(buf, buf+sizeof(buf));
        ASSERT_STREQ(" two words", result);
    }
}
class ReadPasswordFileTest : public ::testing::Test
{
protected:
    std::string pathname_;  // NOLINT(cppcoreguidelines-non-private-member-variables-in-classes)

    void SetUp() override
    {
        // Portable replacement for mkstemp(), which MSVC doesn't have.
        // "x" fails if the file exists, so an existing file is never truncated
        // (or removed by TearDown()); try again with a new name
        std::random_device rd;
        const std::filesystem::path tmpdir = std::filesystem::temp_directory_path();
        for (int attempt = 0; attempt < 100; ++attempt)
        {
            std::string name = "ncpwsafe-pwfile-" + std::to_string(rd()) + "-" + std::to_string(rd());
            std::string pathname = (tmpdir / name).string();
            errno = 0;
            std::FILE *f = std::fopen(pathname.c_str(), "wbx");
            if (f)
            {
                std::fclose(f);
                pathname_ = pathname;
                // Like mkstemp(), only the owner can read the password file
                std::filesystem::permissions(pathname_, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
                return;
            }
            ASSERT_EQ(EEXIST, errno) << "Unable to create " << pathname << ": " << std::strerror(errno);
        }
        FAIL() << "Unable to create a unique file in " << tmpdir;
    }
    void TearDown() override
    {
        if (!pathname_.empty())
        {
            std::error_code ec;
            std::filesystem::remove(pathname_, ec);
        }
    }
    void Write(const std::string &contents)
    {
        std::FILE *f = std::fopen(pathname_.c_str(), "wb");
        ASSERT_NE(nullptr, f);  // NOLINT(clang-analyzer-unix.Stream)
        std::fwrite(contents.data(), 1, contents.size(), f);
        std::fclose(f);
    }
};

TEST_F(ReadPasswordFileTest, ReadsFileWithoutLineEnding)
{
    Write("s3cret");
    std::string password;
    ASSERT_TRUE(ReadPasswordFile(pathname_, password));
    EXPECT_EQ("s3cret", password);
}

TEST_F(ReadPasswordFileTest, RemovesLfAndCrLf)
{
    std::string password;
    Write("s3cret\n");
    ASSERT_TRUE(ReadPasswordFile(pathname_, password));
    EXPECT_EQ("s3cret", password);
    Write("s3cret\r\n");
    ASSERT_TRUE(ReadPasswordFile(pathname_, password));
    EXPECT_EQ("s3cret", password);
}

TEST_F(ReadPasswordFileTest, ReadsFirstLineOnly)
{
    Write("s3cret\nsecond line\n");
    std::string password;
    ASSERT_TRUE(ReadPasswordFile(pathname_, password));
    EXPECT_EQ("s3cret", password);
}

TEST_F(ReadPasswordFileTest, KeepsLeadingAndTrailingSpaces)
{
    Write(" s3 cret \n");
    std::string password;
    ASSERT_TRUE(ReadPasswordFile(pathname_, password));
    EXPECT_EQ(" s3 cret ", password);
}

TEST_F(ReadPasswordFileTest, ReadsPasswordLongerThanBuffer)
{
    std::string long_password(1000, 'x');
    Write(long_password + "\n");
    std::string password;
    ASSERT_TRUE(ReadPasswordFile(pathname_, password));
    EXPECT_EQ(long_password, password);
}

TEST_F(ReadPasswordFileTest, EmptyFileGivesEmptyPassword)
{
    Write("");
    std::string password = "old";
    ASSERT_TRUE(ReadPasswordFile(pathname_, password));
    EXPECT_EQ("", password);
}

TEST_F(ReadPasswordFileTest, MissingFileFails)
{
    std::string password = "unchanged";
    EXPECT_FALSE(ReadPasswordFile("/nonexistent/ncpwsafe-password", password));
    EXPECT_EQ(ENOENT, errno);
    EXPECT_EQ("unchanged", password);
}

TEST(UtilTest, TestZeroString)
{
    std::string str("s3cret");
    const char *data = str.data();
    ZeroString(str);
    EXPECT_TRUE(str.empty());
    EXPECT_EQ(0, std::memcmp(data, "\0\0\0\0\0\0", 6));
}

/**
 * Form fields need a curses screen; nothing is shown on it. On Windows ncurses needs a
 * console for it: without one the tests are skipped
 */
class FieldTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        SetUtf8CtypeLocale();
#ifdef _WIN32
        screen_ = newterm("unknown", stdout, stdin);
#else
        in_ = std::tmpfile();
        out_ = std::tmpfile();
        ASSERT_NE(nullptr, in_);
        ASSERT_NE(nullptr, out_);
        screen_ = newterm("vt100", out_, in_);
#endif
        if (screen_ == nullptr)
        {
            GTEST_SKIP() << "no terminal";
        }
        field_ = new_field(/*height*/ 1, /*width*/ 10, 0, 0, 0, 0);
        ASSERT_NE(nullptr, field_);
        field_opts_off(field_, O_STATIC);
    }

    void TearDown() override
    {
        if (field_ != nullptr) free_field(field_);
        if (screen_ != nullptr)
        {
            endwin();
            delscreen(screen_);
        }
        if (in_ != nullptr) std::fclose(in_);
        if (out_ != nullptr) std::fclose(out_);
    }

    std::FILE *in_ = nullptr;
    std::FILE *out_ = nullptr;
    SCREEN *screen_ = nullptr;
    FIELD *field_ = nullptr;
};

TEST_F(FieldTest, FieldTextKeepsTheField)
{
    set_field_buffer(field_, 0, "s3cret");
    EXPECT_EQ("s3cret", FieldText(field_));
    // Only ncurses' copy of the text is zeroed, not the field
    EXPECT_EQ("s3cret", FieldText(field_));
}

TEST_F(FieldTest, FieldTextLongerThanTheField)
{
    set_field_buffer(field_, 0, "a longer s3cret");
    EXPECT_EQ("a longer s3cret", FieldText(field_));
}

TEST_F(FieldTest, ZeroFieldsBufferClearsTheField)
{
    FIELD *fields[] = {field_, nullptr};
    for (const char *text : {"s3cret", "a longer s3cret"})
    {
        set_field_buffer(field_, 0, text);
        ZeroFieldsBuffer(fields);
        // ncurses makes the text again from the field's own buffer
        EXPECT_EQ("", FieldText(field_));
    }
}

TEST(UtilTest, TestUtf8Length)
{
    EXPECT_EQ(0u, Utf8Length(""));
    EXPECT_EQ(5u, Utf8Length("hello"));
    EXPECT_EQ(5u, Utf8Length("Café!"));
    EXPECT_EQ(4u, Utf8Length("Банк"));
    EXPECT_EQ(3u, Utf8Length("日本語"));
}

using Lines = std::vector<std::string>;

TEST(UtilTest, TestWrapTextFits)
{
    EXPECT_EQ(Lines{}, WrapText("", 10));
    EXPECT_EQ(Lines{"hello"}, WrapText("hello", 10));
    EXPECT_EQ(Lines{"hello"}, WrapText("hello", 5));
    EXPECT_EQ((Lines{"one", "two"}), WrapText("one\ntwo", 10));
    // A newline at the end doesn't add a line, but blank lines in the middle are kept
    EXPECT_EQ(Lines{"one"}, WrapText("one\n", 10));
    EXPECT_EQ((Lines{"one", "", "two"}), WrapText("one\n\ntwo", 10));
}

TEST(UtilTest, TestWrapTextBetweenWords)
{
    EXPECT_EQ((Lines{"Delete", "account", "Bookstore?"}), WrapText("Delete account Bookstore?", 10));
    EXPECT_EQ((Lines{"one two", "three"}), WrapText("one two three", 7));
    EXPECT_EQ((Lines{"one two", "three"}), WrapText("one two three", 8));
    EXPECT_EQ((Lines{"a b c", "d"}), WrapText("a b c d", 5));
}

TEST(UtilTest, TestWrapTextLongWord)
{
    EXPECT_EQ((Lines{"abcd", "efgh", "ij"}), WrapText("abcdefghij", 4));
    EXPECT_EQ((Lines{"File", "/tmp/a/b/c/", "d/e/f.dat", "does not", "exist"}),
              WrapText("File /tmp/a/b/c/d/e/f.dat does not exist", 11));
    // Lines are counted and broken in characters, not bytes
    EXPECT_EQ((Lines{"Сбер", "егат", "ельн", "ый"}), WrapText("Сберегательный", 4));
    EXPECT_EQ((Lines{"Café", "Crème"}), WrapText("Café Crème", 5));
    // A width of 0 is taken as 1
    EXPECT_EQ((Lines{"a", "b"}), WrapText("ab", 0));
}

// The locale tests use POSIX setenv() and nl_langinfo(); on Windows
// main() sets a UTF-8 locale with win32::InitConsole() instead
#ifndef _WIN32
/** Sets LC_ALL for a test, and puts back the environment and LC_CTYPE afterwards */
class Utf8LocaleTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        const char *lc_all = getenv("LC_ALL");
        if (lc_all) saved_lc_all_ = lc_all;
        saved_ctype_ = setlocale(LC_CTYPE, nullptr);
    }
    void TearDown() override
    {
        if (saved_lc_all_) setenv("LC_ALL", saved_lc_all_->c_str(), 1);
        else unsetenv("LC_ALL");
        setlocale(LC_CTYPE, saved_ctype_.c_str());
    }
    static std::string Codeset()
    {
        return nl_langinfo(CODESET);
    }

    std::optional<std::string> saved_lc_all_;  //NOLINT(cppcoreguidelines-non-private-member-variables-in-classes)
    std::string saved_ctype_;  //NOLINT(cppcoreguidelines-non-private-member-variables-in-classes)
};

TEST_F(Utf8LocaleTest, KeepsUtf8Locale)
{
    if (!setlocale(LC_CTYPE, "en_US.UTF-8")) GTEST_SKIP() << "en_US.UTF-8 locale is not installed";
    setenv("LC_ALL", "en_US.UTF-8", 1);
    ASSERT_TRUE(SetUtf8CtypeLocale());
    EXPECT_EQ("UTF-8", Codeset());
    EXPECT_STREQ("en_US.UTF-8", setlocale(LC_CTYPE, nullptr));
}

TEST_F(Utf8LocaleTest, ReplacesCLocale)
{
    setenv("LC_ALL", "C", 1);
    if (!SetUtf8CtypeLocale()) GTEST_SKIP() << "no UTF-8 locale is installed";
    EXPECT_EQ("UTF-8", Codeset());
}

TEST_F(Utf8LocaleTest, ReplacesNonUtf8Locale)
{
    if (!setlocale(LC_CTYPE, "en_US.ISO-8859-15")) GTEST_SKIP() << "en_US.ISO-8859-15 locale is not installed";
    setenv("LC_ALL", "en_US.ISO-8859-15", 1);
    if (!SetUtf8CtypeLocale()) GTEST_SKIP() << "no UTF-8 locale is installed";
    EXPECT_EQ("UTF-8", Codeset());
}

TEST_F(Utf8LocaleTest, PrintableTextUtf8)
{
    if (!setlocale(LC_CTYPE, "C.UTF-8")) GTEST_SKIP() << "C.UTF-8 locale is not installed";
    EXPECT_EQ("Router", PrintableText("Router"));
    EXPECT_EQ("Café", PrintableText("Café"));
    EXPECT_EQ("Bell?é", PrintableText("Bell\aé"));
    EXPECT_EQ("a?b", PrintableText("a\tb"));
    // Not valid UTF-8
    EXPECT_EQ("a?b", PrintableText("a\xff" "b"));
    EXPECT_EQ("?", PrintableText(""));
}

TEST_F(Utf8LocaleTest, DisplayWidthUtf8)
{
    if (!setlocale(LC_CTYPE, "C.UTF-8")) GTEST_SKIP() << "C.UTF-8 locale is not installed";
    EXPECT_EQ(0, DisplayWidth(""));
    EXPECT_EQ(6, DisplayWidth("Router"));
    EXPECT_EQ(4, DisplayWidth("Café"));
    // Wide characters take two columns
    EXPECT_EQ(6, DisplayWidth("日本語"));
    // Not valid UTF-8, a column for each bad byte
    EXPECT_EQ(3, DisplayWidth("a\xff" "b"));
}

TEST_F(Utf8LocaleTest, FitTextUtf8)
{
    if (!setlocale(LC_CTYPE, "C.UTF-8")) GTEST_SKIP() << "C.UTF-8 locale is not installed";
    EXPECT_EQ("Router", FitText("Router", 6, "…"));
    EXPECT_EQ("Rout…", FitText("Router", 5, "…"));
    EXPECT_EQ("Caf…", FitText("Café crème", 4, "…"));
    EXPECT_EQ("Ro~", FitText("Router", 3, "~"));
    // A wide character that doesn't fit is left out whole
    EXPECT_EQ("日…", FitText("日本語", 4, "…"));
    EXPECT_EQ("", FitText("Router", 0, "…"));
    EXPECT_EQ("…", FitText("Router", 1, "…"));
}

TEST_F(Utf8LocaleTest, PrintableTextCLocale)
{
    setlocale(LC_CTYPE, "C");
    EXPECT_EQ("Router", PrintableText("Router"));
    // One '?' for each UTF-8 character, not for each byte
    EXPECT_EQ("Caf?", PrintableText("Café"));
    EXPECT_EQ("????", PrintableText("Банк"));
    EXPECT_EQ("Bell??", PrintableText("Bell\aé"));
}

#endif  // #ifndef _WIN32
