#include <gtest/gtest.h>

#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
#include <utility>

#include "piper/profile.h"

#include "piper/engine/hashed_string.h"

#include "engine_rig.h"
#include "test_helpers.h"

using piper::AttributeSpec;
using piper::NodeId;
using piper::Profile;
using piper::engine::BuildDiagnostic;
using piper::engine::Engine;
using piper::engine::EngineError;
using piper::engine::HashedString;
using piper::fixtures::of_kind;

namespace piper_engine_test
{
    struct ProfileRig : EngineRig
    {
        // Every node in "enable", but for those of `modes`.
        void add_profile(std::string const& name, std::vector<std::pair<NodeId, std::string>> const& modes)
        {
            Profile p;
            p.name = name;
            for (auto const& node : graph.nodes())
            {
                p.per_node[node.id] = "enable";
            }
            for (auto const& [id, mode] : modes)
            {
                p.per_node[id] = mode;
            }
            graph.add_profile(p);
        }

        void tick() { engine.tick("control"); }
    };

    // Two identical sin_wave nodes (phase=pi/2, so the very first
    // compute() writes 1.0) feeding the outputs "pa" and "pb".
    struct TwoSines : ProfileRig
    {
        TwoSines()
        {
            std::string const half_pi = std::to_string(std::numbers::pi_v<double> / 2.0);
            a = add("sin_wave<float>", "a", { { "phase", half_pi } });
            b = add("sin_wave<float>", "b", { { "phase", half_pi } });
            link({ a, "out" }, { add("external_output<float>", "pa", { { "value", "pa" } }), "in" });
            link({ b, "out" }, { add("external_output<float>", "pb", { { "value", "pb" } }), "in" });
        }

        // The outputs, zero until a tick runs their sine.
        void expect_outputs(float pa, float pb)
        {
            EXPECT_NEAR(**engine.output<float>("pa"), pa, 1e-5f);
            EXPECT_NEAR(**engine.output<float>("pb"), pb, 1e-5f);
        }

        NodeId a{piper::invalid_node_id};
        NodeId b{piper::invalid_node_id};
    };

    // Counts on_mode_change() calls and records the member it saw.
    class ModeProbe final : public piper::engine::Step
    {
    public:
        std::error_code declare_io() override { declare_output<double>("out", out_); return {}; }
        std::error_code on_mode_change(HashedString mode) override
        {
            ++calls;
            last_mode = std::string{ mode.name };
            out_      = std::stod(*member("k"));
            return {};
        }
        std::error_code compute(HashedString) override { return {}; }

        int         calls{0};
        std::string last_mode;

    private:
        double out_{};
    };

    // Accepts every mode at build, then fails once armed.
    class FlakyStep final : public piper::engine::Step
    {
    public:
        std::error_code declare_io() override { declare_output<double>("out", out_); return {}; }
        std::error_code on_mode_change(HashedString) override
        {
            if (armed)
            {
                throw std::runtime_error("boom");
            }
            return {};
        }
        std::error_code compute(HashedString) override { ++ticks; return {}; }

        bool armed{false};
        int  ticks{0};

    private:
        double out_{};
    };
}

using namespace piper_engine_test;

TEST(EngineProfile, DefaultProfileAppliesOnBuildAndDisablesNodes)
{
    TwoSines rig;
    rig.graph.set_node_mode("default", rig.b, "disable");
    ASSERT_TRUE(rig.build());
    EXPECT_EQ(rig.engine.current_profile(), HashedString{"default"});

    rig.tick();
    rig.expect_outputs(1.0f, 0.0f);
}

TEST(EngineProfile, SetProfileUngatesPreviouslyDisabledNode)
{
    TwoSines rig;
    rig.add_profile("silent", { { rig.b, "disable" } });
    rig.add_profile("loud", {});
    rig.graph.set_default_profile_name("silent");
    ASSERT_TRUE(rig.build());

    rig.tick();
    rig.expect_outputs(1.0f, 0.0f);

    EXPECT_EQ(rig.engine.set_profile("loud"), std::error_code{});
    EXPECT_EQ(rig.engine.current_profile(), HashedString{"loud"});
    rig.tick();
    EXPECT_NEAR(**rig.engine.output<float>("pb"), 1.0f, 1e-5f);
}

TEST(EngineProfile, MovedEngineKeepsItsDisabledNodes)
{
    TwoSines rig;
    rig.graph.set_node_mode("default", rig.b, "disable");
    rig.add_profile("loud", {});

    auto source = std::make_unique<Engine>();
    ASSERT_TRUE(source->build(rig.graph, rig.steps).ok);
    rig.engine = Engine{ std::move(*source) };
    source.reset();

    rig.tick();
    rig.expect_outputs(1.0f, 0.0f);

    EXPECT_EQ(rig.engine.set_profile("loud"), std::error_code{});
    rig.tick();
    EXPECT_NEAR(**rig.engine.output<float>("pb"), 1.0f, 1e-5f);
}

TEST(EngineProfile, UnknownProfileIsRefused)
{
    TwoSines rig;
    rig.graph.set_node_mode("default", rig.b, "disable");
    ASSERT_TRUE(rig.build());

    EXPECT_EQ(rig.engine.set_profile("undeclared"), EngineError::UnknownProfile);
    EXPECT_EQ(rig.engine.set_profile(""), EngineError::UnknownProfile);
    EXPECT_EQ(rig.engine.set_profile(""), std::errc::no_such_file_or_directory);
    EXPECT_EQ(rig.engine.current_profile(), HashedString{"default"});
    rig.tick();
    rig.expect_outputs(1.0f, 0.0f);
}

TEST(EngineProfile, GraphWithoutExplicitProfileRunsInItsDefaultProfile)
{
    TwoSines rig;
    ASSERT_TRUE(rig.build());
    EXPECT_EQ(rig.engine.current_profile(), HashedString{"default"});

    rig.tick();
    rig.expect_outputs(1.0f, 1.0f);
}

TEST(EngineProfile, NodeWithoutModeFailsBuild)
{
    TwoSines rig;
    Profile partial;
    partial.name = "partial";
    for (auto const& node : rig.graph.nodes())
    {
        if (node.id != rig.b)
        {
            partial.per_node[node.id] = "enable";
        }
    }
    rig.graph.add_profile(partial);

    EXPECT_FALSE(rig.build());
    auto const invalid = of_kind(rig.diagnostics, BuildDiagnostic::Kind::InvalidProfile);
    ASSERT_EQ(invalid.size(), 1u);
    EXPECT_EQ(invalid[0].node_id, rig.b);
}

TEST(EngineProfile, StepModeIsReadableAndChangesAcrossProfiles)
{
    TwoSines rig;
    rig.add_profile("slow", { { rig.a, "low_gain" }, { rig.b, "passthrough" } });
    rig.add_profile("fast", { { rig.a, "high_gain" } });
    rig.graph.set_default_profile_name("slow");
    ASSERT_TRUE(rig.build());

    auto* a = rig.engine.step_for(rig.a);
    auto* b = rig.engine.step_for(rig.b);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    EXPECT_EQ(a->current_mode(),    HashedString{"low_gain"});
    EXPECT_EQ(b->current_mode(),    HashedString{"passthrough"});
    EXPECT_EQ(a->current_profile(), HashedString{"slow"});

    EXPECT_EQ(rig.engine.set_profile("fast"), std::error_code{});
    EXPECT_EQ(a->current_mode(),    HashedString{"high_gain"});
    EXPECT_EQ(b->current_mode(),    HashedString{"enable"});
    EXPECT_EQ(a->current_profile(), HashedString{"fast"});
}

TEST(EngineProfile, MemberOverloadsFollowTheNodeMode)
{
    ProfileRig rig;
    auto const gain  = rig.add("constant<float>", "gain", { { "value", "100.0" } });
    auto const probe = rig.add("external_output<float>", "probe", { { "value", "probe" } });
    rig.link({ gain, "out" }, { probe, "in" });

    rig.graph.rename_node_mode(gain, "enable", "tight");
    rig.graph.add_node_mode(gain, "loose", std::size_t(-1));
    rig.graph.add_node_mode(gain, "bypass", std::size_t(-1));
    rig.graph.set_mode_overload(gain, "value", "tight", "1.0");
    rig.graph.set_mode_overload(gain, "value", "loose", "10.0");
    rig.add_profile("run",  { { gain, "loose" } });
    rig.add_profile("fast", { { gain, "tight" } });
    rig.add_profile("slow", { { gain, "bypass" } });
    rig.graph.set_default_profile_name("run");
    ASSERT_TRUE(rig.build());

    auto const* out = rig.engine.output<float>("probe").value_or(nullptr);
    ASSERT_NE(out, nullptr);
    rig.tick();
    EXPECT_FLOAT_EQ(*out, 10.0f);

    EXPECT_EQ(rig.engine.set_profile("fast"), std::error_code{});
    rig.tick();
    EXPECT_FLOAT_EQ(*out, 1.0f);

    rig.engine.set_profile("slow");          // no overload: the default value
    rig.tick();
    EXPECT_FLOAT_EQ(*out, 100.0f);
}

TEST(EngineProfile, OnModeChangeRunsOnlyForNodesWhoseModeChanged)
{
    ProfileRig rig;
    rig.add_step<ModeProbe>("mode_probe");
    auto const type = make_type("mode_probe", {
        { "k",   "double", AttributeSpec::Role::Member, "1" },
        { "out", "double", AttributeSpec::Role::Output, "" },
    });
    auto const a_id = rig.add(type, "a");
    auto const b_id = rig.add(type, "b");
    rig.graph.add_node_mode(a_id, "fast", std::size_t(-1));
    rig.graph.set_mode_overload(a_id, "k", "fast", "5");
    rig.add_profile("one", {});
    rig.add_profile("two", { { a_id, "fast" } });
    rig.graph.set_default_profile_name("one");
    ASSERT_TRUE(rig.build());

    auto const& a = dynamic_cast<ModeProbe&>(*rig.engine.step_for(a_id));
    auto const& b = dynamic_cast<ModeProbe&>(*rig.engine.step_for(b_id));
    int const a_after_build = a.calls;
    int const b_after_build = b.calls;
    EXPECT_EQ(a.last_mode, "enable");

    rig.engine.set_profile("two");
    EXPECT_EQ(a.calls, a_after_build + 1);
    EXPECT_EQ(a.last_mode, "fast");
    EXPECT_EQ(b.calls, b_after_build);
    EXPECT_DOUBLE_EQ(*a.output<double>("out"), 5.0);

    rig.engine.set_profile("one");
    EXPECT_DOUBLE_EQ(*a.output<double>("out"), 1.0);
}

TEST(EngineProfile, BadOverloadValueFailsBuild)
{
    ProfileRig rig;
    auto const id = rig.add("constant<float>", "k");
    rig.graph.add_node_mode(id, "broken", std::size_t(-1));
    rig.graph.set_mode_overload(id, "value", "broken", "not a number");

    EXPECT_FALSE(rig.build());
    auto const failed = of_kind(rig.diagnostics, BuildDiagnostic::Kind::ModeChangeFailed);
    ASSERT_EQ(failed.size(), 1u);
    EXPECT_EQ(failed[0].node_id, id);
}

TEST(EngineProfile, ThrowingModeChangeStopsTheEngine)
{
    ProfileRig rig;
    rig.add_step<FlakyStep>("flaky");
    auto const id = rig.add(make_type("flaky", { { "out", "double", AttributeSpec::Role::Output, "" } }), "f");
    rig.graph.add_node_mode(id, "other", std::size_t(-1));
    rig.add_profile("other", { { id, "other" } });
    ASSERT_TRUE(rig.build());

    auto& step = dynamic_cast<FlakyStep&>(*rig.engine.step_for(id));
    rig.tick();
    EXPECT_EQ(step.ticks, 1);

    step.armed = true;
    EXPECT_THROW(rig.engine.set_profile("other"), std::runtime_error);
    rig.tick();
    EXPECT_EQ(step.ticks, 1);
}
