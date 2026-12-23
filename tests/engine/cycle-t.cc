#include "piper/label.h"

#include "engine_rig.h"
#include "test_helpers.h"

using piper::LabelKind;
using piper::engine::BuildDiagnostic;
using piper::fixtures::any_of_kind;
using piper::fixtures::of_kind;
using piper_engine_test::EngineRig;

TEST(EngineBuild, CycleIsDiagnosedWithOffendingLink)
{
    EngineRig rig;
    auto const a = rig.add("low_pass<float>", "a");
    auto const b = rig.add("low_pass<float>", "b");
    auto const link_ab = rig.link({ a, "out" }, { b, "in" });
    auto const link_ba = rig.link({ b, "out" }, { a, "in" });

    EXPECT_FALSE(rig.build());
    EXPECT_FALSE(any_of_kind(rig.diagnostics, BuildDiagnostic::Kind::UnknownStageOnPin));
    auto const cycles = of_kind(rig.diagnostics, BuildDiagnostic::Kind::CycleDetected);
    ASSERT_EQ(cycles.size(), 1u);
    EXPECT_TRUE(cycles[0].link_id == link_ab or cycles[0].link_id == link_ba);
}

TEST(EngineBuild, SelfLoopIsRejectedAsCycle)
{
    EngineRig rig;
    auto const a    = rig.add("low_pass<float>", "a");
    auto const self = rig.link({ a, "out" }, { a, "in" });

    EXPECT_FALSE(rig.build());
    auto const cycles = of_kind(rig.diagnostics, BuildDiagnostic::Kind::CycleDetected);
    ASSERT_EQ(cycles.size(), 1u);
    EXPECT_EQ(cycles[0].link_id, self);
}

TEST(EngineBuild, LabelClusterFeedbackLoopIsRejectedAsCycle)
{
    EngineRig rig;
    auto const a   = rig.add("low_pass<float>", "a");
    auto const in  = rig.graph.add_label(LabelKind::In,  "loop", {});
    auto const out = rig.graph.add_label(LabelKind::Out, "loop", {});
    rig.link({ a, "out" }, { in, piper::label_pin_name });
    rig.link({ out, piper::label_pin_name }, { a, "in" });

    EXPECT_FALSE(rig.build());
    EXPECT_TRUE(any_of_kind(rig.diagnostics, BuildDiagnostic::Kind::CycleDetected));
}
