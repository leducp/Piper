#include <gtest/gtest.h>

#include "engine_rig.h"

using piper::AttributeSpec;
using piper::engine::hash_name;
using piper::engine::Step;

namespace piper_engine_test
{
    // A device-style step: publishes a measurement in "read" and consumes a
    // command in "write" (per-pin stages) -- the Bus pattern from
    // docs/v2_format.md, one physical device spanning two stages.
    class MotorStep final : public Step
    {
    public:
        static constexpr auto READ  = hash_name("read");
        static constexpr auto WRITE = hash_name("write");

        std::error_code declare_io() override
        {
            declare_output<double>("position", position_);
            declare_input<double>("torque_cmd");
            return {};
        }

        std::error_code compute(piper::engine::HashedString current) override
        {
            if (current.id == READ)
            {
                position_ = ++revs_;
            }
            else if (current.id == WRITE)
            {
                applied_ = *input<double>("torque_cmd");
            }
            return {};
        }

        double applied() const { return applied_; }

    private:
        double position_{0.0};
        double revs_{0.0};
        double applied_{0.0};
    };

    // A transform-style step: forwards the measurement in "read", emits the
    // command in "control". Its torque output feeds BACK into the motor --
    // the bidirectional cross-stage pair.
    class TransformStep final : public Step
    {
    public:
        static constexpr auto READ    = hash_name("read");
        static constexpr auto CONTROL = hash_name("control");

        std::error_code declare_io() override
        {
            declare_input<double>("position_in");
            declare_output<double>("torque_out", torque_);
            return {};
        }

        std::error_code compute(piper::engine::HashedString current) override
        {
            if (current.id == READ)
            {
                seen_at_read_ = *input<double>("position_in");
            }
            else if (current.id == CONTROL)
            {
                torque_ = seen_at_read_ * 2.0;
            }
            return {};
        }

        double seen_at_read() const { return seen_at_read_; }

    private:
        double torque_{0.0};
        double seen_at_read_{0.0};
    };
}

// motor.position[read] -> transform.position_in, and
// transform.torque_out[control] -> motor.torque_cmd[write].
// Both nodes are active in "read", but the back-link's pins are not: it must
// order nothing there. Filtering links by node membership alone drags the
// back-link into "read" and reports a false cycle.
TEST(EngineBuild, CrossStageBackLinkIsNotACycle)
{
    piper_engine_test::EngineRig rig({ "read", "control", "write" });
    rig.add_step<piper_engine_test::MotorStep>("test_motor");
    rig.add_step<piper_engine_test::TransformStep>("test_transform");

    // Transform first: with the forward link filtered away too, NodeId
    // tie-breaking would run it before the motor in "read" and it would see
    // a stale position -- so this order also guards the forward edge.
    auto const transform_id = rig.add(piper_engine_test::make_type("test_transform", {
        { "position_in", "double", AttributeSpec::Role::Input,  "" },
        { "torque_out",  "double", AttributeSpec::Role::Output, "" },
    }), "transform");
    auto const motor_id = rig.add(piper_engine_test::make_type("test_motor", {
        { "position",   "double", AttributeSpec::Role::Output, "" },
        { "torque_cmd", "double", AttributeSpec::Role::Input,  "" },
    }), "motor");
    ASSERT_FALSE(rig.graph.set_attr_stages(motor_id, "torque_cmd", { "write" }));
    ASSERT_FALSE(rig.graph.set_attr_stages(transform_id, "torque_out", { "control" }));
    rig.link({ motor_id, "position" }, { transform_id, "position_in" });
    rig.link({ transform_id, "torque_out" }, { motor_id, "torque_cmd" });
    ASSERT_TRUE(rig.build());

    auto* motor     = dynamic_cast<piper_engine_test::MotorStep*>(rig.engine.step_for(motor_id));
    auto* transform = dynamic_cast<piper_engine_test::TransformStep*>(rig.engine.step_for(transform_id));
    ASSERT_NE(motor,     nullptr);
    ASSERT_NE(transform, nullptr);

    for (int i = 1; i <= 3; ++i)
    {
        rig.engine.tick("read");
        // Forward link still orders "read": the transform sees THIS tick's
        // measurement, not last tick's.
        EXPECT_EQ(transform->seen_at_read(), static_cast<double>(i));
        rig.engine.tick("control");
        rig.engine.tick("write");
        EXPECT_EQ(motor->applied(), 2.0 * i);
    }
}
