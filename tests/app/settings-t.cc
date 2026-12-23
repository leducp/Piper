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
        std::filesystem::path dir{ std::filesystem::path(::testing::TempDir()) / "piper_settings_test" };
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
}
