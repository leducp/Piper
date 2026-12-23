#include <gtest/gtest.h>

#include "piper/engine/step.h"

using piper::engine::EngineError;
using piper::engine::HashedString;
using piper::engine::Step;

namespace piper_engine_test
{
    class EarlyClockStep final : public Step
    {
    public:
        EarlyClockStep() : early{ now() } {}
        std::error_code compute(HashedString) override { return {}; }

        piper::result<piper::engine::nanoseconds> early;
    };

    class IdleStep final : public Step
    {
    public:
        std::error_code compute(HashedString) override { return {}; }
    };
}

TEST(UnbuiltStep, AccessorsFail)
{
    EXPECT_EQ(piper_engine_test::EarlyClockStep{}.early.error(), EngineError::NotBuilt);

    piper_engine_test::IdleStep step;
    double storage = 0.0;
    EXPECT_EQ(step.now().error(), EngineError::NotBuilt);
    EXPECT_EQ(step.pin_active("in", "control").error(), EngineError::NotBuilt);
    EXPECT_EQ(step.member("gain").error(), EngineError::NotBuilt);
    EXPECT_EQ(step.input<double>("in").error(), EngineError::NotBuilt);
    EXPECT_EQ(step.input<double>("in").error(), EngineError::NotBuilt);
    EXPECT_EQ(step.output<double>("out").error(), EngineError::NotBuilt);
    EXPECT_EQ(step.set_output("out", 1.0), EngineError::NotBuilt);
    EXPECT_EQ(step.current_profile().error(), EngineError::NotBuilt);
    EXPECT_EQ(step.current_mode().error(), EngineError::NotBuilt);
    EXPECT_EQ(step.supported_modes().error(), EngineError::NotBuilt);
    EXPECT_EQ(step.declare_input<double>("in"), EngineError::NotBuilt);
    EXPECT_EQ(step.declare_output("out", storage), EngineError::NotBuilt);
    EXPECT_EQ(step.declare_external_input("x", storage), EngineError::NotBuilt);
    EXPECT_EQ(step.declare_external_output("y", storage), EngineError::NotBuilt);
}
