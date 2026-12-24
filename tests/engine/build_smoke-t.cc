#include "engine_rig.h"
#include "test_helpers.h"

using piper::engine::BuildDiagnostic;
using piper::fixtures::of_kind;

namespace piper_engine_test
{
    struct LinearChain : EngineRig
    {
        LinearChain()
        {
            auto const src    = add("constant<float>", "src", { { "value", "1.0" } });
            auto const filter = add("low_pass<float>", "filter", { { "cutoff", "10.0" } });
            auto const probe  = add("external_output<float>", "probe");
            link({ src, "out" }, { filter, "in" });
            link({ filter, "out" }, { probe, "in" });
        }
    };
}

using namespace piper_engine_test;

TEST(EngineBuild, BuildSucceedsForLinearGraph)
{
    LinearChain rig;
    ASSERT_TRUE(rig.build());
    EXPECT_TRUE(rig.diagnostics.empty());
    EXPECT_EQ(rig.engine.stages().size(), 1u);
}

TEST(EngineBuild, UnwiredRequiredInputFailsBuild)
{
    EngineRig rig;
    auto const filter = rig.add("low_pass<float>", "filter");
    auto const probe  = rig.add("external_output<float>", "probe");
    rig.link({ filter, "out" }, { probe, "in" });

    // low_pass "in" is required, "dt_in" is not.
    EXPECT_FALSE(rig.build());
    auto const unresolved = of_kind(rig.diagnostics, BuildDiagnostic::Kind::UnresolvedInput);
    ASSERT_EQ(unresolved.size(), 1u);
    EXPECT_EQ(unresolved[0].node_id, filter);
    EXPECT_EQ(unresolved[0].attr_name, "in");
}

TEST(EngineName, DefaultsEmptyAndSurvivesBuild)
{
    LinearChain rig;
    EXPECT_TRUE(rig.engine.name().empty());

    rig.engine.set_name("motor_loop");
    EXPECT_EQ(rig.engine.name(), "motor_loop");

    ASSERT_TRUE(rig.build());
    EXPECT_EQ(rig.engine.name(), "motor_loop");
}
