#include <gtest/gtest.h>

#include <stdexcept>

#include "piper/engine/step.h"

using piper::engine::HashedString;
using piper::engine::Step;

namespace piper_engine_test
{
    class EarlyClockStep final : public Step
    {
    public:
        EarlyClockStep() { now(); }
        void compute(HashedString) override {}
    };

    class IdleStep final : public Step
    {
    public:
        void compute(HashedString) override {}
    };
}

TEST(UnbuiltStep, AccessorsThrow)
{
    EXPECT_THROW(piper_engine_test::EarlyClockStep{}, std::logic_error);

    piper_engine_test::IdleStep step;
    double storage = 0.0;
    EXPECT_THROW(step.now(),                                 std::logic_error);
    EXPECT_THROW(step.pin_active("in", "control"),           std::logic_error);
    EXPECT_THROW(step.member("gain"),                        std::logic_error);
    EXPECT_THROW(step.input<double>("in"),                   std::logic_error);
    EXPECT_THROW(step.has_input("in"),                       std::logic_error);
    EXPECT_THROW(step.output<double>("out"),                 std::logic_error);
    EXPECT_THROW(step.set_output("out", 1.0),                std::logic_error);
    EXPECT_THROW(step.current_profile(),                     std::logic_error);
    EXPECT_THROW(step.current_mode(),                        std::logic_error);
    EXPECT_THROW(step.supported_modes(),                     std::logic_error);
    EXPECT_THROW(step.declare_input<double>("in"),           std::logic_error);
    EXPECT_THROW(step.declare_output("out", storage),        std::logic_error);
    EXPECT_THROW(step.declare_external_input("x", storage),  std::logic_error);
    EXPECT_THROW(step.declare_external_output("y", storage), std::logic_error);
}
