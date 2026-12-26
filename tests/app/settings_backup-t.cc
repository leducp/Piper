#include "window_test.h"

#include <filesystem>
#include <string>

#include "piper/app/settings.h"
#include "piper/file.h"

using namespace piper;
using namespace piper::studio;
namespace fs = std::filesystem;

namespace piper::studio
{
    struct SettingsBackup : MainWindowTest
    {
        std::string const path{ settings_path() };
        std::string const kept{ path + ".bad" };

        void write(std::string const& text)
        {
            fs::create_directories(fs::path(path).parent_path());
            ASSERT_FALSE(write_file(path, text));
        }
    };
}

TEST_F(SettingsBackup, MalformedSettingsAreKeptAndLogged)
{
    for (std::string const text : { "{ \"font_size\": 20, ", "[1, 2]" })
    {
        write(text);
        open_window();
        EXPECT_TRUE(logged("settings.json.bad")) << text;
        Settings settings;
        settings.font_size = 18.0f;
        ASSERT_FALSE(save_settings(settings));
        EXPECT_EQ(read_file(kept).value_or("none"), text);
        EXPECT_EQ(load_settings().font_size, 18.0f);
    }
}

TEST_F(SettingsBackup, SettingsBrokenDuringTheSessionAreKeptAndLogged)
{
    EXPECT_FALSE(logged("settings.json.bad"));
    write("{");
    ASSERT_FALSE(write_file(folder.path("a.piper"), R"({ "version": 3, "pipelines": [ {} ] })"));
    ASSERT_FALSE(window->load_file(folder.path("a.piper")));
    EXPECT_TRUE(logged("settings.json.bad"));
    EXPECT_EQ(read_file(kept).value_or("none"), "{");
    EXPECT_EQ(load_settings().recent_files.value().size(), 1u);
}

TEST_F(SettingsBackup, UnreadableSettingsAreKept)
{
    write("{ \"font_size\": 20 }");
    fs::permissions(path, fs::perms::none);
    if (read_file(path))
    {
        fs::permissions(path, fs::perms::owner_all);
        GTEST_SKIP() << "permissions do not stop this user";
    }
    ASSERT_FALSE(save_settings(Settings{}));
    fs::permissions(kept, fs::perms::owner_all);
    EXPECT_EQ(read_file(kept).value_or("none"), "{ \"font_size\": 20 }");
}
