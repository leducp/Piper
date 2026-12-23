#include "engine_rig.h"

using piper::engine::BuildDiagnostic;

TEST(EngineBuild, MissingFactoryEmitsDiagnostic)
{
    piper_engine_test::EngineRig rig;
    rig.steps = {};
    auto const src = rig.add("constant<float>", "src");

    EXPECT_FALSE(rig.build());
    ASSERT_EQ(rig.diagnostics.size(), 1u);
    EXPECT_EQ(rig.diagnostics[0].kind, BuildDiagnostic::Kind::UnknownStepFactory);
    EXPECT_EQ(rig.diagnostics[0].node_id, src);
}
