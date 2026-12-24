#include <gtest/gtest.h>

#include "engine_rig.h"

using piper::AttributeSpec;
using piper::engine::Step;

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
}

TEST(EngineTick, PerPinStagesActivateStepInExtraStage)
{
    piper_engine_test::EngineRig rig({ "control", "feedback" });
    rig.add_step<piper_engine_test::CounterStep>("test_counter");
    auto const counter = rig.add(piper_engine_test::make_type("test_counter", {
        { "out", "int32_t", AttributeSpec::Role::Output, "" },
    }), "counter");
    auto const probe_id = rig.add("external_output<int32_t>", "probe", { { "value", "probe" } }, "feedback");

    // Per-pin stage override: counter's "out" is active in BOTH stages,
    // so the counter step ticks during "control" and "feedback".
    ASSERT_FALSE(rig.graph.set_attr_stages(counter, "out", { "control", "feedback" }));
    rig.link({ counter, "out" }, { probe_id, "in" });
    ASSERT_TRUE(rig.build());

    for (int i = 0; i < 5; ++i)
    {
        rig.engine.tick("control");
    }
    rig.engine.tick("feedback");

    auto* ctr   = dynamic_cast<piper_engine_test::CounterStep*>(rig.engine.step_for(counter));
    auto const* probe = rig.engine.output<int32_t>("probe").value_or(nullptr);
    ASSERT_NE(ctr,   nullptr);
    ASSERT_NE(probe, nullptr);

    EXPECT_EQ(ctr->ticks(),  6);
    EXPECT_EQ(*probe, 6);
}
