#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <string>

#include "piper/file.h"

using namespace piper;
namespace fs = std::filesystem;

namespace piper_migrate_cli_test
{
    struct MigrateCli : ::testing::Test
    {
        fs::path    dir;
        std::string current{ R"({ "version": 3, "pipelines": [ { "name": "main" } ] })" };

        void SetUp() override
        {
            dir = fs::path(::testing::TempDir())
                / (std::string("piper_migrate_") + ::testing::UnitTest::GetInstance()->current_test_info()->name());
            fs::remove_all(dir);
            fs::create_directories(dir);
            ASSERT_FALSE(write_file(dir / "current.piper", current));
            ASSERT_FALSE(write_file(dir / "v1.json", R"({ "main": { "Nodes": {}, "Links": [] } })"));
        }
        void TearDown() override { fs::remove_all(dir); }

        bool migrate(fs::path const& input, fs::path const& output = {})
        {
            std::string command = fs::path(PIPER_MIGRATE_CLI).make_preferred().string() + " " + input.string();
            if (not output.empty())
            {
                command += " -o " + output.string();
            }
            return std::system(command.c_str()) == 0;
        }
    };

    TEST_F(MigrateCli, ConvertsAV1File)
    {
        EXPECT_TRUE(migrate(dir / "v1.json"));
        EXPECT_TRUE(fs::exists(dir / "v1.piper"));
    }

    TEST_F(MigrateCli, NeverOverwritesItsInput)
    {
        EXPECT_FALSE(migrate(dir / "current.piper"));
        EXPECT_EQ(read_file(dir / "current.piper"), current);
        EXPECT_FALSE(migrate(dir / "v1.json", dir / "." / "v1.json"));
        EXPECT_NE(read_file(dir / "v1.json")->find("Nodes"), std::string::npos);
    }

    TEST_F(MigrateCli, FailsWhenNothingIsConverted)
    {
        EXPECT_FALSE(migrate(dir / "current.piper", dir / "out.piper"));
        EXPECT_FALSE(fs::exists(dir / "out.piper"));
    }

    TEST_F(MigrateCli, FailedWriteExitsNonZero)
    {
        if (not fs::exists("/dev/full"))
        {
            GTEST_SKIP() << "no /dev/full";
        }
        fs::create_symlink("/dev/full", dir / "out.piper.tmp");
        EXPECT_FALSE(migrate(dir / "v1.json", dir / "out.piper"));
        EXPECT_FALSE(fs::exists(dir / "out.piper"));
    }
}
