#include <gtest/gtest.h>

#include <filesystem>
#include <string>

#include "piper/file.h"

using namespace piper;
namespace fs = std::filesystem;

namespace piper_file_test
{
    struct WriteFile : ::testing::Test
    {
        fs::path dir;
        fs::path path;

        void SetUp() override
        {
            dir  = fs::path(::testing::TempDir())
                 / (std::string("piper_file_") + ::testing::UnitTest::GetInstance()->current_test_info()->name());
            path = dir / "a.txt";
            fs::remove_all(dir);
            fs::create_directories(dir);
        }
        void TearDown() override { fs::remove_all(dir); }
    };

    TEST_F(WriteFile, KeepsTheOldFileAsBackup)
    {
        EXPECT_EQ(read_file(path).error(), std::errc::no_such_file_or_directory);
        ASSERT_FALSE(write_file(path, "one", Backup::Yes));
        ASSERT_FALSE(write_file(path, "two", Backup::Yes));
        EXPECT_EQ(read_file(path), "two");
        EXPECT_EQ(read_file(dir / "a.txt.bak"), "one");
        EXPECT_FALSE(fs::exists(dir / "a.txt.tmp"));
    }

    TEST_F(WriteFile, FullDiskLeavesTheFileAndItsBackup)
    {
        if (not fs::exists("/dev/full"))
        {
            GTEST_SKIP() << "no /dev/full";
        }
        ASSERT_FALSE(write_file(path, "one", Backup::Yes));
        ASSERT_FALSE(write_file(path, "two", Backup::Yes));
        fs::create_symlink("/dev/full", dir / "a.txt.tmp");
        // Otherwise the file is now /dev/full, which never ends.
        ASSERT_EQ(write_file(path, "three", Backup::Yes), std::errc::no_space_on_device);
        EXPECT_EQ(read_file(path), "two");
        EXPECT_EQ(read_file(dir / "a.txt.bak"), "one");
    }

    TEST_F(WriteFile, FailsWithoutAFolder)
    {
        EXPECT_TRUE(write_file(dir / "missing" / "a.txt", "one"));
    }

    TEST_F(WriteFile, SymbolicLinkStaysALink)
    {
        std::error_code ec;
        fs::path const link = dir / "link.txt";
        ASSERT_FALSE(write_file(path, "one"));
        fs::create_symlink(path, link, ec);
        if (ec)
        {
            GTEST_SKIP() << "no symbolic links";
        }
        ASSERT_FALSE(write_file(link, "two", Backup::Yes));
        EXPECT_TRUE(fs::is_symlink(link));
        EXPECT_EQ(read_file(path), "two");
        EXPECT_EQ(read_file(dir / "a.txt.bak"), "one");
    }
}
