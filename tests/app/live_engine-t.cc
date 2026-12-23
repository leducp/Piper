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
        void declare_io() override { declare_output<double>("out", out_); }
        void on_mode_change(HashedString mode) override
        {
            if (armed and mode == "other")
            {
                throw std::runtime_error("boom");
            }
        }
        void compute(HashedString) override { ++ticks; }

        bool armed{false};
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
