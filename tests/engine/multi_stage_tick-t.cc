#include <gtest/gtest.h>

#include "piper/attribute.h"
#include "piper/graph.h"
#include "piper/node_type.h"
#include "piper/stage.h"

#include "piper/engine/builtin_steps.h"
#include "piper/engine/engine.h"
#include "piper/engine/registry.h"
#include "piper/engine/step.h"

using piper::AttributeSpec;
using piper::Graph;
using piper::NodeType;
using piper::PinRef;
using piper::Point;
using piper::engine::Engine;
using piper::engine::Step;
using piper::engine::StepRegistry;

namespace piper_engine_test
{
    class CounterStep final : public Step
    {
    public:
        std::error_code declare_io() override
        {
            declare_output<int32_t>("out", out_);
            return {};
        }

        std::error_code compute(piper::engine::HashedString) override
        {
            ++ticks_;
            out_ = ticks_;
            return {};
        }

        int ticks() const { return ticks_; }
        int value() const { return out_;   }

    private:
        int out_{0};
        int ticks_{0};
    };

    NodeType make_counter_meta()
    {
        NodeType nt;
        nt.type     = "test_counter";
        nt.category = "test";
        nt.attributes = {
            { "out", "int32_t", AttributeSpec::Role::Output, "" },
        };
        return nt;
    }
}

TEST(EngineTick, PerPinStagesActivateStepInExtraStage)
{
    Graph g;
    g.add_stage(piper::Stage{ "control",  0xFFFFFFFFu });
    g.add_stage(piper::Stage{ "feedback", 0xFFFFFFFFu });

    NodeType const counter = piper_engine_test::make_counter_meta();
    NodeType probe_meta;
    probe_meta.type     = "external_output<int32_t>";
    probe_meta.attributes = {
        { "in",    "int32_t", AttributeSpec::Role::Input,          "" },
        { "value", "int32_t", AttributeSpec::Role::ExternalOutput, "" },
    };

    auto counter_id = g.add_node(counter,    "ctr",   "control",  Point{ 0.0f, 0.0f });
    auto probe_id   = g.add_node(probe_meta, "probe", "feedback", Point{ 1.0f, 0.0f });
    g.set_attr_value(probe_id, "value", "probe");

    // Per-pin stage override: counter's "out" is active in BOTH stages,
    // so the counter step ticks during "control" and "feedback".
    ASSERT_FALSE(g.set_attr_stages(counter_id, "out",
                                   std::vector<std::string>{ "control", "feedback" }));

    EXPECT_TRUE(g.add_link(PinRef{ counter_id, "out" }, PinRef{ probe_id, "in" }, "int"));

    StepRegistry sr;
    piper::engine::register_builtin_steps(sr);
    sr.add("test_counter", []
    {
        return std::make_shared<piper_engine_test::CounterStep>();
    });

    Engine e;
    auto res = e.build(g, sr);
    std::string build_error;
    if (not res.diagnostics.empty())
    {
        build_error = res.diagnostics.front().message;
    }
    ASSERT_TRUE(res.ok) << build_error;

    for (int i = 0; i < 5; ++i)
    {
        e.tick("control");
    }
    e.tick("feedback");

    auto* ctr   = dynamic_cast<piper_engine_test::CounterStep*>(e.step_for(counter_id));
    auto const* probe = e.output<int32_t>("probe").value_or(nullptr);
    ASSERT_NE(ctr,   nullptr);
    ASSERT_NE(probe, nullptr);

    EXPECT_EQ(ctr->ticks(),  6);
    EXPECT_EQ(*probe, 6);
}
