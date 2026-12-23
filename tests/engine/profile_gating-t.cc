#include <gtest/gtest.h>

#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
#include <utility>

#include "piper/builtin_nodes.h"
#include "piper/graph.h"
#include "piper/modes.h"
#include "piper/profile.h"
#include "piper/registry.h"
#include "piper/stage.h"

#include "piper/engine/builtin_steps.h"
#include "piper/engine/engine.h"
#include "piper/engine/hashed_string.h"
#include "piper/engine/registry.h"

using piper::Graph;
using piper::Profile;
using piper::NodeRegistry;
using piper::PinRef;
using piper::Point;
using piper::engine::Engine;
using piper::engine::HashedString;
using piper::engine::StepRegistry;

namespace
{
    struct TwoSinesGraph
    {
        Graph         g;
        piper::NodeId a_id;
        piper::NodeId b_id;
        piper::NodeId pa_id;
        piper::NodeId pb_id;
    };

    // Two identical sin_wave nodes (phase=pi/2, so the very first
    // compute() writes 1.0) feeding two probes. Caller attaches
    // whatever modes they want before passing to the engine.
    TwoSinesGraph make_two_sines(NodeRegistry const& nr)
    {
        TwoSinesGraph t;
        t.g.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });

        auto const* sw = nr.find("sin_wave<float>");
        auto const* po = nr.find("external_output<float>");

        t.a_id  = t.g.add_node(*sw, "a",  "control", Point{ 0.0f, 0.0f });
        t.b_id  = t.g.add_node(*sw, "b",  "control", Point{ 0.0f, 1.0f });
        t.pa_id = t.g.add_node(*po, "pa", "control", Point{ 1.0f, 0.0f });
        t.pb_id = t.g.add_node(*po, "pb", "control", Point{ 1.0f, 1.0f });
        t.g.set_attr_value(t.pa_id, "value", "pa");
        t.g.set_attr_value(t.pb_id, "value", "pb");

        std::string const half_pi =
            std::to_string(std::numbers::pi_v<double> / 2.0);
        t.g.set_attr_value(t.a_id, "phase", half_pi);
        t.g.set_attr_value(t.b_id, "phase", half_pi);

        EXPECT_TRUE(t.g.add_link(PinRef{ t.a_id, "out" }, PinRef{ t.pa_id, "in" }, "float"));
        EXPECT_TRUE(t.g.add_link(PinRef{ t.b_id, "out" }, PinRef{ t.pb_id, "in" }, "float"));
        return t;
    }
}

namespace piper_profile_test
{
    // Every node in "enable"; callers override the nodes they care about.
    Profile enabled_profile(Graph const& g, std::string const& name)
    {
        Profile p;
        p.name = name;
        for (auto const& node : g.nodes())
        {
            p.per_node[node.id] = "enable";
        }
        return p;
    }
}

using piper_profile_test::enabled_profile;

TEST(EngineProfile, DefaultProfileAppliesOnBuildAndDisablesNodes)
{
    NodeRegistry nr;
    piper::register_builtin_nodes(nr);
    auto t = make_two_sines(nr);
    t.g.set_node_mode("default", t.b_id, "disable");

    StepRegistry sr;
    piper::engine::register_builtin_steps(sr);

    Engine e;
    ASSERT_TRUE(e.build(t.g, sr).ok);
    EXPECT_EQ(e.current_profile(), HashedString{"default"});

    e.tick("control");
    auto const* pa = e.output<float>("pa").value_or(nullptr);
    auto const* pb = e.output<float>("pb").value_or(nullptr);
    ASSERT_NE(pa, nullptr);
    ASSERT_NE(pb, nullptr);
    EXPECT_NEAR(*pa, 1.0f, 1e-5f);
    EXPECT_NEAR(*pb, 0.0f, 1e-5f);
}

TEST(EngineProfile, SetProfileUngatesPreviouslyDisabledNode)
{
    NodeRegistry nr;
    piper::register_builtin_nodes(nr);
    auto t = make_two_sines(nr);

    Profile silent = enabled_profile(t.g, "silent");
    silent.per_node[t.b_id] = "disable";
    t.g.add_profile(silent);
    t.g.add_profile(enabled_profile(t.g, "loud"));
    t.g.set_default_profile_name("silent");

    StepRegistry sr;
    piper::engine::register_builtin_steps(sr);

    Engine e;
    ASSERT_TRUE(e.build(t.g, sr).ok);

    e.tick("control");
    auto const* pb = e.output<float>("pb").value_or(nullptr);
    ASSERT_NE(pb, nullptr);
    EXPECT_NEAR(*pb, 0.0f, 1e-5f);

    EXPECT_EQ(e.set_profile("loud"), std::error_code{});
    EXPECT_EQ(e.current_profile(), HashedString{"loud"});
    e.tick("control");
    EXPECT_NEAR(*pb, 1.0f, 1e-5f);
}

TEST(EngineProfile, MovedEngineKeepsItsDisabledNodes)
{
    NodeRegistry nr;
    piper::register_builtin_nodes(nr);
    auto t = make_two_sines(nr);
    t.g.set_node_mode("default", t.b_id, "disable");
    t.g.add_profile(enabled_profile(t.g, "loud"));

    StepRegistry sr;
    piper::engine::register_builtin_steps(sr);

    auto source = std::make_unique<Engine>();
    ASSERT_TRUE(source->build(t.g, sr).ok);
    Engine moved{ std::move(*source) };
    source.reset();

    moved.tick("control");
    EXPECT_NEAR(**moved.output<float>("pa"), 1.0f, 1e-5f);
    EXPECT_NEAR(**moved.output<float>("pb"), 0.0f, 1e-5f);

    EXPECT_EQ(moved.set_profile("loud"), std::error_code{});
    moved.tick("control");
    EXPECT_NEAR(**moved.output<float>("pb"), 1.0f, 1e-5f);
}

TEST(EngineProfile, UnknownProfileIsRefused)
{
    NodeRegistry nr;
    piper::register_builtin_nodes(nr);
    auto t = make_two_sines(nr);
    t.g.set_node_mode("default", t.b_id, "disable");

    StepRegistry sr;
    piper::engine::register_builtin_steps(sr);

    Engine e;
    ASSERT_TRUE(e.build(t.g, sr).ok);

    EXPECT_EQ(e.set_profile("undeclared"), piper::engine::EngineError::UnknownProfile);
    EXPECT_EQ(e.set_profile(""), piper::engine::EngineError::UnknownProfile);
    EXPECT_EQ(e.set_profile(""), std::errc::no_such_file_or_directory);
    EXPECT_EQ(e.current_profile(), HashedString{"default"});
    e.tick("control");
    auto const* pb = e.output<float>("pb").value_or(nullptr);
    ASSERT_NE(pb, nullptr);
    EXPECT_NEAR(*pb, 0.0f, 1e-5f);
}

TEST(EngineProfile, GraphWithoutExplicitProfileRunsInItsDefaultProfile)
{
    NodeRegistry nr;
    piper::register_builtin_nodes(nr);
    auto t = make_two_sines(nr);

    StepRegistry sr;
    piper::engine::register_builtin_steps(sr);

    Engine e;
    ASSERT_TRUE(e.build(t.g, sr).ok);
    EXPECT_EQ(e.current_profile(), HashedString{"default"});

    e.tick("control");
    auto const* pa = e.output<float>("pa").value_or(nullptr);
    auto const* pb = e.output<float>("pb").value_or(nullptr);
    ASSERT_NE(pa, nullptr);
    ASSERT_NE(pb, nullptr);
    EXPECT_NEAR(*pa, 1.0f, 1e-5f);
    EXPECT_NEAR(*pb, 1.0f, 1e-5f);
}

TEST(EngineProfile, NodeWithoutModeFailsBuild)
{
    NodeRegistry nr;
    piper::register_builtin_nodes(nr);
    auto t = make_two_sines(nr);

    Profile partial = enabled_profile(t.g, "partial");
    partial.per_node.erase(t.b_id);
    t.g.add_profile(partial);

    StepRegistry sr;
    piper::engine::register_builtin_steps(sr);

    Engine e;
    auto const result = e.build(t.g, sr);
    EXPECT_FALSE(result.ok);
    bool found = false;
    for (auto const& d : result.diagnostics)
    {
        if (d.kind == piper::engine::BuildDiagnostic::Kind::InvalidProfile and d.node_id == t.b_id)
        {
            found = true;
        }
    }
    EXPECT_TRUE(found);
}

TEST(EngineProfile, ProfileAndModeHandlesCarryHashOfTheirName)
{
    NodeRegistry nr;
    piper::register_builtin_nodes(nr);
    auto t = make_two_sines(nr);

    Profile loose = enabled_profile(t.g, "loose");
    loose.per_node[t.a_id] = "passthrough";
    t.g.add_profile(loose);
    t.g.set_default_profile_name("loose");

    StepRegistry sr;
    piper::engine::register_builtin_steps(sr);

    Engine e;
    ASSERT_TRUE(e.build(t.g, sr).ok);

    auto* a = e.step_for(t.a_id);
    auto* b = e.step_for(t.b_id);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);

    EXPECT_EQ(a->current_profile()->id, piper::engine::hash_name("loose"));
    EXPECT_EQ(a->current_mode()->id,    piper::engine::hash_name("passthrough"));
    EXPECT_EQ(b->current_mode()->id,    piper::engine::hash_name("enable"));
}

TEST(EngineProfile, StepModeIsReadableAndChangesAcrossProfiles)
{
    NodeRegistry nr;
    piper::register_builtin_nodes(nr);
    auto t = make_two_sines(nr);

    Profile slow = enabled_profile(t.g, "slow");
    slow.per_node[t.a_id] = "low_gain";
    slow.per_node[t.b_id] = "passthrough";
    Profile fast = enabled_profile(t.g, "fast");
    fast.per_node[t.a_id] = "high_gain";
    t.g.add_profile(slow);
    t.g.add_profile(fast);
    t.g.set_default_profile_name("slow");

    StepRegistry sr;
    piper::engine::register_builtin_steps(sr);

    Engine e;
    ASSERT_TRUE(e.build(t.g, sr).ok);

    auto* a = e.step_for(t.a_id);
    auto* b = e.step_for(t.b_id);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    EXPECT_EQ(a->current_mode(),    HashedString{"low_gain"});
    EXPECT_EQ(b->current_mode(),    HashedString{"passthrough"});
    EXPECT_EQ(a->current_profile(), HashedString{"slow"});

    EXPECT_EQ(e.set_profile("fast"), std::error_code{});
    EXPECT_EQ(a->current_mode(),    HashedString{"high_gain"});
    EXPECT_EQ(b->current_mode(),    HashedString{"enable"});
    EXPECT_EQ(a->current_profile(), HashedString{"fast"});
}

TEST(EngineProfile, MemberOverloadsFollowTheNodeMode)
{
    NodeRegistry nr;
    piper::register_builtin_nodes(nr);

    Graph g;
    g.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });

    auto const* ct = nr.find("constant<float>");
    auto const* po = nr.find("external_output<float>");
    ASSERT_NE(ct, nullptr);
    ASSERT_NE(po, nullptr);

    auto gain_id  = g.add_node(*ct, "gain",  "control", Point{ 0.0f, 0.0f });
    auto probe_id = g.add_node(*po, "probe", "control", Point{ 1.0f, 0.0f });
    g.set_attr_value(probe_id, "value", "probe");
    EXPECT_TRUE(g.add_link(PinRef{ gain_id, "out" }, PinRef{ probe_id, "in" }, "float"));

    g.rename_node_mode(gain_id, "enable", "tight");
    g.add_node_mode(gain_id, "loose", std::size_t(-1));
    g.add_node_mode(gain_id, "bypass", std::size_t(-1));
    g.set_attr_value(gain_id, "value", "100.0");
    g.set_mode_overload(gain_id, "value", "tight", "1.0");
    g.set_mode_overload(gain_id, "value", "loose", "10.0");

    Profile run;
    run.name                = "run";
    run.per_node[gain_id]   = "loose";
    run.per_node[probe_id]  = "enable";
    Profile fast;
    fast.name               = "fast";
    fast.per_node[gain_id]  = "tight";
    fast.per_node[probe_id] = "enable";
    Profile slow;
    slow.name               = "slow";
    slow.per_node[gain_id]  = "bypass";
    slow.per_node[probe_id] = "enable";
    g.add_profile(run);
    g.add_profile(fast);
    g.add_profile(slow);
    g.set_default_profile_name("run");

    StepRegistry sr;
    piper::engine::register_builtin_steps(sr);

    Engine e;
    ASSERT_TRUE(e.build(g, sr).ok);
    auto const* probe = e.output<float>("probe").value_or(nullptr);
    ASSERT_NE(probe, nullptr);

    e.tick("control");
    EXPECT_FLOAT_EQ(*probe, 10.0f);

    EXPECT_EQ(e.set_profile("fast"), std::error_code{});
    e.tick("control");
    EXPECT_FLOAT_EQ(*probe, 1.0f);

    e.set_profile("slow");          // no overload: the default value
    e.tick("control");
    EXPECT_FLOAT_EQ(*probe, 100.0f);
}

namespace piper_profile_test
{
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

    piper::NodeType probe_type()
    {
        piper::NodeType nt;
        nt.type       = "mode_probe";
        nt.attributes = {
            { "k",   "double", piper::AttributeSpec::Role::Member, "1" },
            { "out", "double", piper::AttributeSpec::Role::Output, "" },
        };
        return nt;
    }
}

TEST(EngineProfile, OnModeChangeRunsOnlyForNodesWhoseModeChanged)
{
    using piper_profile_test::ModeProbe;
    auto a = std::make_shared<ModeProbe>();
    auto b = std::make_shared<ModeProbe>();

    Graph g;
    g.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });
    auto const a_id = g.add_node(piper_profile_test::probe_type(), "a", "control", Point{});
    auto const b_id = g.add_node(piper_profile_test::probe_type(), "b", "control", Point{});
    g.add_node_mode(a_id, "fast", std::size_t(-1));
    g.set_mode_overload(a_id, "k", "fast", "5");

    Profile one;
    one.name           = "one";
    one.per_node[a_id] = "enable";
    one.per_node[b_id] = "enable";
    Profile two;
    two.name           = "two";
    two.per_node[a_id] = "fast";
    two.per_node[b_id] = "enable";
    g.add_profile(one);
    g.add_profile(two);
    g.set_default_profile_name("one");

    StepRegistry sr;
    sr.add("mode_probe", [&, n = 0]() mutable -> std::shared_ptr<piper::engine::Step>
    {
        ++n;
        if (n == 1)
        {
            return a;
        }
        return b;
    });

    Engine e;
    ASSERT_TRUE(e.build(g, sr).ok);
    int const a_after_build = a->calls;
    int const b_after_build = b->calls;
    EXPECT_EQ(a->last_mode, "enable");

    e.set_profile("two");
    EXPECT_EQ(a->calls, a_after_build + 1);
    EXPECT_EQ(a->last_mode, "fast");
    EXPECT_EQ(b->calls, b_after_build);
    EXPECT_DOUBLE_EQ(*a->output<double>("out"), 5.0);

    e.set_profile("one");
    EXPECT_DOUBLE_EQ(*a->output<double>("out"), 1.0);
}

TEST(EngineProfile, BadOverloadValueFailsBuild)
{
    NodeRegistry nr;
    piper::register_builtin_nodes(nr);

    Graph g;
    g.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });
    auto const id = g.add_node(*nr.find("constant<float>"), "k", "control", Point{});
    g.add_node_mode(id, "broken", std::size_t(-1));
    g.set_mode_overload(id, "value", "broken", "not a number");

    StepRegistry sr;
    piper::engine::register_builtin_steps(sr);

    Engine e;
    auto const result = e.build(g, sr);
    EXPECT_FALSE(result.ok);
    bool found = false;
    for (auto const& d : result.diagnostics)
    {
        if (d.kind == piper::engine::BuildDiagnostic::Kind::ModeChangeFailed and d.node_id == id)
        {
            found = true;
        }
    }
    EXPECT_TRUE(found);
}

namespace piper_profile_test
{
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

TEST(EngineProfile, ThrowingModeChangeStopsTheEngine)
{
    auto step = std::make_shared<piper_profile_test::FlakyStep>();

    piper::NodeType nt;
    nt.type       = "flaky";
    nt.attributes = { { "out", "double", piper::AttributeSpec::Role::Output, "" } };

    Graph g;
    g.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });
    auto const id = g.add_node(nt, "f", "control", Point{});
    g.add_node_mode(id, "other", std::size_t(-1));
    Profile one;
    one.name         = "one";
    one.per_node[id] = "enable";
    Profile two;
    two.name         = "two";
    two.per_node[id] = "other";
    g.add_profile(one);
    g.add_profile(two);
    g.set_default_profile_name("one");

    StepRegistry sr;
    sr.add("flaky", [step]() -> std::shared_ptr<piper::engine::Step> { return step; });

    Engine e;
    ASSERT_TRUE(e.build(g, sr).ok);
    e.tick("control");
    EXPECT_EQ(step->ticks, 1);

    step->armed = true;
    EXPECT_THROW(e.set_profile("two"), std::runtime_error);
    e.tick("control");
    EXPECT_EQ(step->ticks, 1);
}
