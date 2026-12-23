#include <gtest/gtest.h>

#include <filesystem>
#include <string>

#include "app_folder.h"
#include "piper/app/node_packs.h"
#include "piper/app/settings.h"
#include "piper/builtin_nodes.h"
#include "piper/file.h"
#include "piper/registry.h"

using namespace piper;
using namespace piper::studio;

namespace piper_node_packs_test
{
    struct NodePacks : ::testing::Test
    {
        AppFolder    folder;
        NodeRegistry registry;
        std::string  sample{ std::string{ PIPER_SOURCE_DIR } + "/examples/node_packs/sample.json" };

        void SetUp() override { register_builtin_nodes(registry); }
    };

    TEST_F(NodePacks, SampleAddsItsTypesOnce)
    {
        std::size_t const builtin = registry.size();
        NodePackLoadResult const first = load_node_pack(sample, registry);
        EXPECT_EQ(first.added, 3);
        EXPECT_EQ(first.skipped, 0);
        EXPECT_TRUE(first.errors.empty());
        EXPECT_TRUE(first.warnings.empty());
        EXPECT_EQ(registry.size(), builtin + 3);

        NodeType const* threshold = registry.find("threshold<float>");
        ASSERT_NE(threshold, nullptr);
        EXPECT_EQ(threshold->attributes.size(), 5u);
        EXPECT_EQ(registry.library_of("threshold<float>"), "user");

        NodePackLoadResult const second = load_node_pack(sample, registry);
        EXPECT_EQ(second.added, 0);
        EXPECT_EQ(second.skipped, 3);
        EXPECT_EQ(registry.size(), builtin + 3);
    }

    TEST_F(NodePacks, BadFilesAreReported)
    {
        std::size_t const builtin = registry.size();
        std::string const missing   = folder.path("missing.json");
        std::string const malformed = folder.path("malformed.json");
        std::string const partial   = folder.path("partial.json");
        ASSERT_FALSE(write_file(malformed, "{"));
        ASSERT_FALSE(write_file(partial, R"({ "version": 3, "types": [ { "help": "no name" }, { "type": "good" } ] })"));

        for (std::string const& path : { missing, malformed })
        {
            NodePackLoadResult const r = load_node_pack(path, registry);
            ASSERT_EQ(r.errors.size(), 1u) << path;
            EXPECT_TRUE(r.errors[0].starts_with(path)) << r.errors[0];
            EXPECT_EQ(registry.size(), builtin);
        }

        NodePackLoadResult const r = load_node_pack(partial, registry);
        EXPECT_TRUE(r.errors.empty());
        ASSERT_EQ(r.warnings.size(), 1u);
        EXPECT_TRUE(r.warnings[0].starts_with(partial)) << r.warnings[0];
        EXPECT_EQ(r.added, 1);
        EXPECT_NE(registry.find("good"), nullptr);
    }

    TEST_F(NodePacks, TheUserFolderIsLoadedInNameOrder)
    {
        EXPECT_EQ(auto_load_node_packs(registry).added, 0);

        std::filesystem::path const packs = user_path("XDG_CONFIG_HOME", "/.config", "nodes");
        ASSERT_TRUE(packs.string().starts_with(folder.path("config"))) << packs;
        std::filesystem::create_directories(packs);
        ASSERT_FALSE(write_file(packs / "b.json", R"({ "version": 3, "types": [ { "type": "shared", "help": "b" } ] })"));
        ASSERT_FALSE(write_file(packs / "a.json", R"({ "version": 3, "types": [ { "type": "shared", "help": "a" } ] })"));
        ASSERT_FALSE(write_file(packs / "c.json", "{"));
        ASSERT_FALSE(write_file(packs / "notes.txt", "not a pack"));

        NodePackLoadResult const r = auto_load_node_packs(registry);
        EXPECT_EQ(r.added, 1);
        EXPECT_EQ(r.skipped, 1);
        EXPECT_EQ(r.errors.size(), 1u);
        ASSERT_NE(registry.find("shared"), nullptr);
        EXPECT_EQ(registry.find("shared")->help, "a");
    }
}
