#include <gtest/gtest.h>

#include <string>

#include "piper/builtin_nodes.h"
#include "piper/file.h"
#include "piper/serialize_v2.h"

using namespace piper;

TEST(Example, EveryFileLoadsCleanly)
{
    struct Example
    {
        char const* path;
        std::size_t nodes;
        std::size_t links;
        std::size_t stages;
        std::size_t profiles;
    };
    Example const examples[] = {
        { "filter_demo/filter_demo.piper",                                  6,  5, 3, 1 },
        { "am_radio/am_radio.piper",                                       15, 14, 3, 1 },
        { "pid_demo/pid_demo.piper",                                        9,  9, 3, 3 },
        { "motor_control_dual_jacobian/motor_control_dual_jacobian.piper",  7,  6, 3, 1 },
        { "multi_rate_demo/multi_rate_demo.piper",                          9,  9, 2, 1 },
        { "multi_rate_demo/multi_rate_studio.piper",                       24, 30, 2, 3 },
        { "signals/signals.piper",                                         11,  7, 1, 1 },
    };
    NodeRegistry reg;
    register_builtin_nodes(reg);
    for (auto const& example : examples)
    {
        SCOPED_TRACE(example.path);
        auto const text = read_file(std::string{ PIPER_SOURCE_DIR } + "/examples/" + example.path);
        ASSERT_TRUE(text) << text.error().message();

        auto const loaded = v2::deserialize(*text, reg);
        EXPECT_TRUE(loaded.diagnostics.empty());
        EXPECT_EQ(loaded.graph.nodes().size(),    example.nodes);
        EXPECT_EQ(loaded.graph.links().size(),    example.links);
        EXPECT_EQ(loaded.graph.stages().size(),   example.stages);
        EXPECT_EQ(loaded.graph.profiles().size(), example.profiles);
    }
}
