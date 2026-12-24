#include "engine_rig.h"
#include "test_helpers.h"

using piper::engine::BuildDiagnostic;

TEST(EngineBuild, MalformedMemberValueEmitsModeChangeFailed)
{
    piper_engine_test::EngineRig rig;
    auto const src = rig.add("constant<float>", "src", { { "value", "not-a-number" } });

    EXPECT_FALSE(rig.build());
    auto const failed = piper::fixtures::of_kind(rig.diagnostics, BuildDiagnostic::Kind::ModeChangeFailed);
    ASSERT_FALSE(failed.empty());
    for (auto const& d : failed)
    {
        EXPECT_EQ(d.node_id, src);
    }
}
