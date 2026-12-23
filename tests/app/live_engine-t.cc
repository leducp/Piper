#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>

#include "piper/graph.h"
#include "piper/profile.h"
#include "piper/stage.h"

#include "piper/engine/engine.h"
#include "piper/engine/hashed_string.h"
#include "piper/engine/registry.h"

#include "piper/app/live_engine.h"

using piper::engine::HashedString;
using piper::studio::activate_profile;

namespace piper_app_test
{
    // Accepts every mode at build; throws on entering "other" once armed.
    class ModeTrapStep final : public piper::engine::Step
    {
    public:
        std::error_code declare_io() override { declare_output<double>("out", out_); return {}; }
        std::error_code on_mode_change(HashedString mode) override
        {
            if (armed and mode == "other")
            {
                throw std::runtime_error("boom");
            }
            return {};
        }
        std::error_code compute(HashedString) override
        {
            if (broken)
            {
                return std::make_error_code(std::errc::broken_pipe);
            }
            ++ticks;
            return {};
        }

        bool armed{false};
        bool broken{false};
        int  ticks{0};

    private:
        double out_{};
    };

    struct TrapPipeline
    {
        std::shared_ptr<ModeTrapStep> step{ std::make_shared<ModeTrapStep>() };
        piper::Graph                  graph;
        piper::engine::StepRegistry   steps;
        piper::engine::Engine         engine;

        TrapPipeline()
        {
            piper::NodeType nt;
            nt.type       = "trap";
            nt.attributes = { { "out", "double", piper::AttributeSpec::Role::Output, "" } };

            graph.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });
            auto const id = graph.add_node(nt, "t", "control", piper::Point{});
            graph.add_node_mode(id, "other", std::size_t(-1));
            piper::Profile base;
            base.name         = "base";
            base.per_node[id] = "enable";
            piper::Profile trap;
            trap.name         = "trap";
            trap.per_node[id] = "other";
            graph.add_profile(base);
            graph.add_profile(trap);
            graph.set_default_profile_name("base");

            auto shared = step;
            steps.add("trap", [shared]() -> std::shared_ptr<piper::engine::Step> { return shared; });
        }
    };
}

using piper_app_test::TrapPipeline;

TEST(LiveEngine, ActivatesAKnownProfile)
{
    TrapPipeline p;
    ASSERT_TRUE(p.engine.build(p.graph, p.steps).ok);
    EXPECT_EQ(activate_profile(p.engine, "trap"), "");
    EXPECT_EQ(p.engine.current_profile(), "trap");
}

TEST(LiveEngine, UnknownProfileIsReported)
{
    TrapPipeline p;
    ASSERT_TRUE(p.engine.build(p.graph, p.steps).ok);
    EXPECT_NE(activate_profile(p.engine, "missing"), "");
    EXPECT_EQ(p.engine.current_profile(), "base");
}

TEST(LiveEngine, ThrowingModeChangeIsCaughtAndReported)
{
    TrapPipeline p;
    ASSERT_TRUE(p.engine.build(p.graph, p.steps).ok);
    p.engine.tick("control");
    ASSERT_EQ(p.step->ticks, 1);

    p.step->armed = true;
    std::string const failure = activate_profile(p.engine, "trap");
    EXPECT_NE(failure.find("boom"), std::string::npos) << failure;
    p.engine.tick("control");
    EXPECT_EQ(p.step->ticks, 1);
}

TEST(LiveEngine, AFailingStepStopsTheBaseTickAndIsAProblem)
{
    TrapPipeline p;
    ASSERT_TRUE(p.engine.build(p.graph, p.steps).ok);
    piper::studio::LiveTimeline timeline;
    piper::studio::scope::Scope scope;
    scope.capture.restart({}, { "control" });
    EXPECT_FALSE(piper::studio::run_base_tick(p.engine, timeline, scope));
    ASSERT_EQ(scope.capture.history().size(), 1u);

    p.step->broken = true;
    std::error_code const error = piper::studio::run_base_tick(p.engine, timeline, scope);
    EXPECT_EQ(error, std::errc::broken_pipe);
    EXPECT_EQ(scope.capture.history().size(), 1u);
    piper::Diagnostic const problem = piper::studio::step_problem(p.engine, p.graph, error);
    EXPECT_EQ(problem.node_id, p.graph.nodes().front().id);
    EXPECT_EQ(problem.message, "'t' stopped the run: " + error.message());
}

TEST(LiveEngine, SchedulingRuleIsTheEnginesOwn)
{
    TrapPipeline p;
    piper::NodeId const id = p.graph.nodes().front().id;
    auto const never_runs = [&]
    {
        auto const result = p.engine.build(p.graph, p.steps);
        return std::any_of(result.diagnostics.begin(), result.diagnostics.end(), [](auto const& d)
        {
            return d.kind == piper::engine::BuildDiagnostic::Kind::NodeNeverScheduled;
        });
    };
    EXPECT_TRUE(piper::is_scheduled(p.graph, *p.graph.find_node(id)));
    EXPECT_FALSE(never_runs());

    p.graph.set_node_stage(id, "");
    EXPECT_FALSE(piper::is_scheduled(p.graph, *p.graph.find_node(id)));
    EXPECT_TRUE(never_runs());

    p.graph.set_attr_stages(id, "out", { "control" });
    EXPECT_TRUE(piper::is_scheduled(p.graph, *p.graph.find_node(id)));
    EXPECT_FALSE(never_runs());
}

TEST(LiveEngine, BuildErrorsBecomeProblemsOfTheGraph)
{
    piper::NodeType nt;
    nt.type       = "block";
    nt.attributes = { { "in",  "double", piper::AttributeSpec::Role::Input,  "" },
                      { "out", "double", piper::AttributeSpec::Role::Output, "" } };
    piper::Graph graph;
    graph.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });
    auto const a    = graph.add_node(nt, "a", "control", piper::Point{});
    auto const b    = graph.add_node(nt, "b", "control", piper::Point{});
    auto const wire = *graph.add_link({ a, "out" }, { b, "in" }, "double");

    using Kind = piper::engine::BuildDiagnostic::Kind;
    piper::engine::Engine::BuildResult result;
    result.diagnostics = {
        { Kind::NodeNeverScheduled, "node has no active stage", a, {}, {} },
        { Kind::TypeMismatchAtLink, "types differ", b, "in", wire },
        { Kind::CycleDetected, "cycle", piper::invalid_node_id, "", wire },
        { Kind::InvalidProfile, "no default profile", {}, {}, {} },
    };
    std::vector<piper::Diagnostic> const problems = piper::studio::build_problems(result, graph);
    ASSERT_EQ(problems.size(), 3u);
    EXPECT_EQ(problems[0].kind, piper::Diagnostic::Kind::BuildFailed);
    EXPECT_EQ(problems[0].message, "types differ");
    EXPECT_EQ(problems[0].node_id, b);
    EXPECT_EQ(problems[0].link_id, piper::invalid_link_id);
    EXPECT_EQ(problems[1].link_id, wire);
    EXPECT_EQ(problems[1].node_id, b);
    EXPECT_EQ(problems[1].attr_name, "in");
    EXPECT_EQ(problems[2].node_id, piper::invalid_node_id);
}

TEST(LiveEngine, OneErrorPerPin)
{
    using piper::Diagnostic;
    Diagnostic unwired;
    unwired.kind      = Diagnostic::Kind::UnwiredInput;
    unwired.node_id   = 1;
    unwired.attr_name = "in";
    Diagnostic warning;
    warning.kind    = Diagnostic::Kind::DisconnectedNode;
    warning.node_id = 2;

    Diagnostic on_pin  = unwired;
    on_pin.kind        = Diagnostic::Kind::BuildFailed;
    Diagnostic on_node = warning;
    on_node.kind       = Diagnostic::Kind::BuildFailed;
    Diagnostic nowhere;
    nowhere.kind = Diagnostic::Kind::BuildFailed;

    std::vector<Diagnostic> problems{ unwired, warning };
    piper::studio::add_build_problems(problems, { on_pin, on_node, on_node, nowhere, nowhere });
    ASSERT_EQ(problems.size(), 5u);
    EXPECT_EQ(problems[2].node_id, 2u);
    EXPECT_EQ(problems[3].node_id, piper::invalid_node_id);
}

TEST(LiveEngine, BaseTickRunsTheStagesDueAndRecords)
{
    TrapPipeline p;
    ASSERT_TRUE(p.engine.build(p.graph, p.steps).ok);
    piper::studio::LiveTimeline timeline{ 1 };
    timeline.set_timing("control", { 3, 0 });
    piper::studio::scope::Scope scope;
    scope.capture.restart({}, { "control" });
    for (int i = 0; i < 4; ++i)
    {
        run_base_tick(p.engine, timeline, scope);
    }
    EXPECT_EQ(p.step->ticks, 2);
    EXPECT_EQ(timeline.ticks(), 4u);
    EXPECT_EQ(scope.capture.history().fired, (std::vector<uint64_t>{ 1, 0, 0, 1 }));
    EXPECT_DOUBLE_EQ(scope.capture.history().time.back(), 0.004);
}
