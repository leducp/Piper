#include "engine_rig.h"
#include "test_helpers.h"

using piper::engine::BuildDiagnostic;
using piper::fixtures::any_of_kind;

namespace piper_engine_test
{
    // Two filters in a loop.
    struct LoopRig : EngineRig
    {
        LoopRig(std::vector<std::string> const& stages, std::string const& stage_of_a) : EngineRig(stages)
        {
            a = add("low_pass<float>", "a", {}, stage_of_a);
            b = add("low_pass<float>", "b", {}, "control");
            link({ a, "out" }, { b, "in" });
            link({ b, "out" }, { a, "in" });
        }

        piper::NodeId a{piper::invalid_node_id};
        piper::NodeId b{piper::invalid_node_id};
    };
}

using piper_engine_test::LoopRig;

// A pin on an unknown stage is active nowhere: it orders nothing, which would
// hide the cycle.
TEST(PinStageTypoCycle, TypoedPinStageBreaksCycleButFailsBuild)
{
    LoopRig rig({ "control" }, "control");
    ASSERT_FALSE(rig.graph.set_attr_stages(rig.b, "out", { "cntrol" }));

    EXPECT_FALSE(rig.build());
    EXPECT_TRUE(any_of_kind(rig.diagnostics, BuildDiagnostic::Kind::UnknownStageOnPin));
}

// remove_stage() leaves the stages of the pins alone.
TEST(PinStageTypoCycle, StageRemovedUnderStagedPinFailsBuild)
{
    LoopRig rig({ "control", "extra" }, "control");
    ASSERT_FALSE(rig.graph.set_attr_stages(rig.b, "out", { "extra" }));
    rig.graph.remove_stage("extra");

    EXPECT_FALSE(rig.build());
    EXPECT_TRUE(any_of_kind(rig.diagnostics, BuildDiagnostic::Kind::UnknownStageOnPin));
}

// The pins without stages inherit the unknown one.
TEST(PinStageTypoCycle, TypoedHomeStageThroughDefaultPinFailsBuild)
{
    LoopRig rig({ "control" }, "cntrol");

    EXPECT_FALSE(rig.build());
    EXPECT_TRUE(any_of_kind(rig.diagnostics, BuildDiagnostic::Kind::UnknownStageOnPin));
}
