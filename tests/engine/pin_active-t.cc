#include <gtest/gtest.h>

#include <memory>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include "piper/builtin_nodes.h"
#include "piper/graph.h"
#include "piper/node_type.h"
#include "piper/registry.h"
#include "piper/stage.h"

#include "piper/engine/builtin_steps.h"
#include "piper/engine/engine.h"
#include "piper/engine/registry.h"
#include "piper/engine/step.h"

using piper::AttributeSpec;
using piper::Graph;
using piper::NodeId;
using piper::NodeType;
using piper::PinRef;
using piper::Point;
using piper::engine::Engine;
using piper::engine::HashedString;
using piper::engine::Step;
using piper::engine::StepRegistry;

namespace piper_engine_test
{
    using Seen = std::tuple<std::string, bool, bool>;

    class PinRecorder final : public Step
    {
    public:
        void declare_io() override
        {
            declare_input<double>("in");
            declare_output<double>("out", out_);
        }

        void on_mode_change(HashedString) override
        {
            in_on_sample_at_build = pin_active("in", HashedString{ "sample" });
        }

        void compute(HashedString stage) override
        {
            seen.emplace_back(std::string{ stage.name }, pin_active("in", stage), pin_active("out", stage));
        }

        std::vector<Seen> seen;
        bool              in_on_sample_at_build{false};

    private:
        double out_{0.0};
    };

    // [sample] constant -> recorder.in (staged on sample); recorder lives on control.
    struct PinRig
    {
        Graph        graph;
        StepRegistry steps;
        Engine       engine;
        NodeId       recorder{piper::invalid_node_id};
        NodeId       external{piper::invalid_node_id};

        PinRig(std::vector<std::string> const& in_stages)
        {
            piper::NodeRegistry nodes;
            piper::register_builtin_nodes(nodes);
            piper::engine::register_builtin_steps(steps);
            steps.add("pin_recorder", [] { return std::make_shared<PinRecorder>(); });

            graph.add_stage(piper::Stage{ "sample",  0xFFFFFFFFu });
            graph.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });

            NodeType nt;
            nt.type       = "pin_recorder";
            nt.category   = "test";
            nt.attributes = {
                { "in",  "double", AttributeSpec::Role::Input,  "" },
                { "out", "double", AttributeSpec::Role::Output, "" },
            };
            auto const source = graph.add_node(*nodes.find("constant<double>"), "source", "sample", Point{ 0.0f, 0.0f });
            recorder = graph.add_node(nt, "recorder", "control", Point{ 1.0f, 0.0f });
            graph.set_attr_stages(recorder, "in", in_stages);
            EXPECT_TRUE(graph.add_link(PinRef{ source, "out" }, PinRef{ recorder, "in" }, "double"));
            external = graph.add_node(*nodes.find("external_input<double>"), "external", "sample", Point{ 0.0f, 1.0f });
        }

        PinRecorder& step()
        {
            return dynamic_cast<PinRecorder&>(*engine.step_for(recorder));
        }
    };
}

TEST(PinActive, InputStagedOnEventStage)
{
    piper_engine_test::PinRig rig({ "sample" });
    ASSERT_TRUE(rig.engine.build(rig.graph, rig.steps).ok);

    rig.engine.tick("sample");
    rig.engine.tick("control");
    rig.engine.play();

    std::vector<piper_engine_test::Seen> const expected{
        { "sample",  true,  false },
        { "control", false, true  },
        { "sample",  true,  false },
        { "control", false, true  },
    };
    EXPECT_EQ(rig.step().seen, expected);
}

TEST(PinActive, PinWithoutStagesFollowsTheNode)
{
    piper_engine_test::PinRig rig({});
    ASSERT_TRUE(rig.engine.build(rig.graph, rig.steps).ok);

    rig.engine.tick("control");
    rig.engine.tick("sample");

    std::vector<piper_engine_test::Seen> const expected{ { "control", true, true } };
    EXPECT_EQ(rig.step().seen, expected);
}

TEST(PinActive, PinOnSeveralStages)
{
    piper_engine_test::PinRig rig({ "sample", "control" });
    ASSERT_TRUE(rig.engine.build(rig.graph, rig.steps).ok);

    rig.engine.play();

    std::vector<piper_engine_test::Seen> const expected{
        { "sample",  true, false },
        { "control", true, true  },
    };
    EXPECT_EQ(rig.step().seen, expected);
}

TEST(PinActive, KnownDuringBuildCallbacks)
{
    piper_engine_test::PinRig rig({ "sample" });
    ASSERT_TRUE(rig.engine.build(rig.graph, rig.steps).ok);
    EXPECT_TRUE(rig.step().in_on_sample_at_build);
}

TEST(PinActive, UnknownStageIsInactive)
{
    piper_engine_test::PinRig rig({ "sample" });
    ASSERT_TRUE(rig.engine.build(rig.graph, rig.steps).ok);
    rig.engine.tick("sample");
    EXPECT_FALSE(rig.step().pin_active("in", HashedString{ "no_such_stage" }));
}

TEST(PinActive, UnknownPinThrows)
{
    piper_engine_test::PinRig rig({ "sample" });
    ASSERT_TRUE(rig.engine.build(rig.graph, rig.steps).ok);
    rig.engine.tick("sample");
    EXPECT_THROW(rig.step().pin_active("no_such_pin", HashedString{ "sample" }), std::out_of_range);
}

TEST(PinActive, ExternalAttributeIsNotAPin)
{
    piper_engine_test::PinRig rig({ "sample" });
    ASSERT_TRUE(rig.engine.build(rig.graph, rig.steps).ok);
    rig.engine.tick("sample");
    Step& external = *rig.engine.step_for(rig.external);
    EXPECT_TRUE(external.pin_active("out", HashedString{ "sample" }));
    EXPECT_THROW(external.pin_active("value", HashedString{ "sample" }), std::out_of_range);
}
