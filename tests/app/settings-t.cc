#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "piper/app/settings.h"

using namespace piper::studio;

namespace piper_settings_test
{
    using Pins = std::vector<std::string>;

    struct SettingsFile : ::testing::Test
    {
        std::filesystem::path dir{ std::filesystem::path(::testing::TempDir())
                                   / (std::string("piper_settings_") + ::testing::UnitTest::GetInstance()->current_test_info()->name()) };
        std::string           path{ (dir / "settings.json").string() };

        void SetUp() override    { std::filesystem::remove_all(dir); }
        void TearDown() override { std::filesystem::remove_all(dir); }

        void save(std::string const& file, std::string const& pipeline, Pins pins)
        {
            Settings s;
            s.probes.emplace();
            (*s.probes)[file][pipeline] = std::move(pins);
            save_settings(s, path);
        }
    };

    TEST_F(SettingsFile, FileKeyIgnoresHowThePathIsWritten)
    {
        std::string const absolute = (std::filesystem::current_path() / "examples" / "a.piper").string();
        EXPECT_EQ(settings_file_key("examples/a.piper"), settings_file_key(absolute));
        EXPECT_EQ(settings_file_key("./examples/../examples/a.piper"), settings_file_key(absolute));
        EXPECT_NE(settings_file_key("examples/b.piper"), settings_file_key(absolute));
    }

    TEST_F(SettingsFile, ProbesAreKeptPerFileAndPipeline)
    {
        // Joined into one string, these two would be the same key.
        save("/a#b", "c", Pins{ "1:out" });
        save("/a", "b#c", Pins{ "2:out" });
        save("/a", "main", Pins{ "3:out", "4:out" });

        Settings const loaded = load_settings(path);
        ASSERT_TRUE(loaded.probes.has_value());
        EXPECT_EQ(loaded.probes->at("/a#b").at("c"), Pins{ "1:out" });
        EXPECT_EQ(loaded.probes->at("/a").at("b#c"), Pins{ "2:out" });
        EXPECT_EQ(loaded.probes->at("/a").at("main"), (Pins{ "3:out", "4:out" }));

        save("/a", "main", Pins{});
        save("/a#b", "c", Pins{});
        Settings const cleared = load_settings(path);
        EXPECT_EQ(cleared.probes->count("/a#b"), 0u);
        EXPECT_EQ(cleared.probes->at("/a").count("main"), 0u);
        EXPECT_EQ(cleared.probes->at("/a").count("b#c"), 1u);
    }

    TEST_F(SettingsFile, MalformedProbesAreSkipped)
    {
        std::filesystem::create_directories(dir);
        std::ofstream{ path } << R"({"probes": {"/a#p": ["1:out"], "/a": {"p": "1:out", "q": ["2:out", 3]}}})";
        Settings const loaded = load_settings(path);
        ASSERT_TRUE(loaded.probes.has_value());
        EXPECT_EQ(loaded.probes->count("/a#p"), 0u);
        EXPECT_EQ(loaded.probes->at("/a").count("p"), 0u);
        EXPECT_EQ(loaded.probes->at("/a").at("q"), Pins{ "2:out" });
    }

    TEST_F(SettingsFile, TimingIsKeptPerFileAndPipeline)
    {
        auto const save_timing = [&](std::string const& pipeline, PipelineTiming const& timing)
        {
            Settings s;
            s.timing.emplace();
            (*s.timing)["/a"][pipeline] = timing;
            save_settings(s, path);
        };
        save("/a", "main", Pins{ "1:out" });
        save_timing("main", { nanoseconds{ 500'000 }, { { "slow", { 20, 3 } } } });
        save_timing("other", { LiveTimeline::default_tick, { { "slow", { 7, 0 } } } });

        Settings const loaded = load_settings(path);
        ASSERT_TRUE(loaded.timing.has_value());
        PipelineTiming const& main = loaded.timing->at("/a").at("main");
        EXPECT_EQ(main.tick, nanoseconds{ 500'000 });
        EXPECT_EQ(main.stages.at("slow"), (StageTiming{ 20, 3 }));
        EXPECT_EQ(loaded.timing->at("/a").at("other").tick, LiveTimeline::default_tick);
        EXPECT_EQ(loaded.probes->at("/a").at("main"), Pins{ "1:out" });

        save_timing("main", {});
        save_timing("other", {});
        EXPECT_TRUE(load_settings(path).timing->empty());
    }

    TEST_F(SettingsFile, MalformedTimingLeavesTheRest)
    {
        std::filesystem::create_directories(dir);
        std::ofstream{ path } << R"({"probes": {"/a": {"p": ["1:out"]}}, "timing": {"/a": {"p": {"stages": 3}}}})";
        Settings const loaded = load_settings(path);
        EXPECT_FALSE(loaded.timing.has_value());
        EXPECT_EQ(loaded.probes->at("/a").at("p"), Pins{ "1:out" });
    }

    TEST_F(SettingsFile, FullDiskIsReportedAndLeavesTheFile)
    {
        if (not std::filesystem::exists("/dev/full"))
        {
            GTEST_SKIP() << "no /dev/full";
        }
        save("/a", "main", Pins{ "1:out" });
        std::filesystem::create_symlink("/dev/full", path + ".tmp");
        // Otherwise the file is now /dev/full, which never ends.
        ASSERT_TRUE(save_settings(Settings{}, path));
        EXPECT_EQ(load_settings(path).probes->at("/a").at("main"), Pins{ "1:out" });
    }
}
