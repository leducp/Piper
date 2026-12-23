#include "piper/label.h"
#include "piper/vec.h"

#include "engine_rig.h"
#include "test_helpers.h"

using piper::LabelKind;
using piper::Vec2;
using piper::engine::BuildDiagnostic;
using piper_engine_test::EngineRig;

namespace piper_engine_test
{
    bool any_message_contains(std::vector<BuildDiagnostic> const& diagnostics, std::string const& text)
    {
        for (auto const& d : diagnostics)
        {
            if (d.message.find(text) != std::string::npos)
            {
                return true;
            }
        }
        return false;
    }
}

using piper_engine_test::any_message_contains;

TEST(EngineTick, ConstantPropagatesThroughLowPass)
{
    EngineRig rig;
    auto const src    = rig.add("constant<float>", "src", { { "value", "1.0" } });
    auto const filter = rig.add("low_pass<float>", "filter", { { "cutoff", "10.0" } });
    auto const probe  = rig.add("external_output<float>", "probe", { { "value", "probe" } });
    rig.link({ src, "out" }, { filter, "in" });
    rig.link({ filter, "out" }, { probe, "in" });
    ASSERT_TRUE(rig.build());

    for (int i = 0; i < 1000; ++i)
    {
        rig.engine.tick("control");
    }

    auto const* out = rig.engine.output<float>("probe").value_or(nullptr);
    ASSERT_NE(out, nullptr);
    EXPECT_NEAR(*out, 1.0f, 1e-3f);
}

TEST(EngineTick, LabelClusterRoutesValueFromInToOut)
{
    EngineRig rig;
    auto const src   = rig.add("constant<float>", "src", { { "value", "7.0" } });
    auto const in    = rig.graph.add_label(LabelKind::In,  "tap", {});
    auto const out   = rig.graph.add_label(LabelKind::Out, "tap", {});
    auto const probe = rig.add("external_output<float>", "probe", { { "value", "probe" } });
    rig.link({ src, "out" }, { in, piper::label_pin_name });
    rig.link({ out, piper::label_pin_name }, { probe, "in" });
    ASSERT_TRUE(rig.build());

    rig.engine.tick("control");

    auto const* value = rig.engine.output<float>("probe").value_or(nullptr);
    ASSERT_NE(value, nullptr);
    EXPECT_FLOAT_EQ(*value, 7.0f);
}

TEST(EngineTick, LabelOutWithoutInFlagsDiagnostic)
{
    EngineRig rig;
    auto const out   = rig.graph.add_label(LabelKind::Out, "tap", {});
    auto const probe = rig.add("external_output<float>", "probe");
    rig.link({ out, piper::label_pin_name }, { probe, "in" });

    EXPECT_FALSE(rig.build());
    EXPECT_TRUE(any_message_contains(rig.diagnostics, "no label_in"));
}

TEST(EngineTick, LabelClusterTypeMismatchFlagsDiagnostic)
{
    EngineRig rig;
    auto const src   = rig.add("constant<float>", "src");
    auto const in    = rig.graph.add_label(LabelKind::In,  "tap", {});
    auto const out   = rig.graph.add_label(LabelKind::Out, "tap", {});
    auto const probe = rig.add("external_output<int32_t>", "probe");
    rig.link({ src, "out" }, { in, piper::label_pin_name });
    rig.link({ out, piper::label_pin_name }, { probe, "in" });

    EXPECT_FALSE(rig.build());
    EXPECT_TRUE(piper::fixtures::any_of_kind(rig.diagnostics, BuildDiagnostic::Kind::TypeMismatchAtLink));
}

TEST(EngineTick, LabelInWithoutOutFlagsDiagnostic)
{
    EngineRig rig;
    auto const src = rig.add("constant<float>", "src");
    auto const in  = rig.graph.add_label(LabelKind::In, "orphan", {});
    rig.link({ src, "out" }, { in, piper::label_pin_name });

    EXPECT_FALSE(rig.build());
    EXPECT_TRUE(any_message_contains(rig.diagnostics, "no label_out"));
}

TEST(EngineTick, LabelClusterWithMultipleInsFlagsDiagnostic)
{
    EngineRig rig;
    for (char const* name : { "src_a", "src_b" })
    {
        auto const src = rig.add("constant<float>", name);
        auto const in  = rig.graph.add_label(LabelKind::In, "tap", {});
        rig.link({ src, "out" }, { in, piper::label_pin_name });
    }

    EXPECT_FALSE(rig.build());
    EXPECT_TRUE(any_message_contains(rig.diagnostics, "multiple label_in"));
}

TEST(EngineTick, Vec2ConstantsAddComponentWise)
{
    EngineRig rig;
    auto const a   = rig.add("constant<vec2<float>>", "a", { { "value", "1,2" } });
    auto const b   = rig.add("constant<vec2<float>>", "b", { { "value", "10,20" } });
    auto const sum = rig.add("add<vec2<float>>", "sum");
    rig.link({ a, "out" }, { sum, "a" });
    rig.link({ b, "out" }, { sum, "b" });
    ASSERT_TRUE(rig.build());
    rig.engine.tick("control");

    Vec2<float> const v = *rig.engine.step_for(sum)->output<Vec2<float>>("out");
    EXPECT_FLOAT_EQ(v.x, 11.0f);
    EXPECT_FLOAT_EQ(v.y, 22.0f);
}
