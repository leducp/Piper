#include <gtest/gtest.h>

#include "engine_rig.h"

using piper::AttributeSpec;
using piper::engine::Step;

namespace piper_engine_test
{
    class OptionalCommandStep final : public Step
    {
    public:
        std::error_code declare_io() override
        {
            declare_output<double>("out", out_);
            declare_input<double>("command", /*optional=*/true);
            return {};
        }

        std::error_code compute(piper::engine::HashedString) override
        {
            if (input<double>("command"))
            {
                out_ = *input<double>("command");
            }
            else
            {
                out_ = fallback_;
            }
            return {};
        }

    private:
        double out_{0.0};
        double fallback_{-1.0};
    };
}

TEST(EngineOptionalInput, OptionalUnwiredInputBuildsAndReadsSafely)
{
    using namespace piper_engine_test;

    EngineRig rig;
    rig.add_step<OptionalCommandStep>("optional_command");
    auto const id = rig.add(make_type("optional_command", {
        { "out",     "double", AttributeSpec::Role::Output, "" },
        { "command", "double", AttributeSpec::Role::Input,  "", true },
    }), "dev");
    ASSERT_TRUE(rig.build());
    EXPECT_TRUE(rig.diagnostics.empty());

    // compute() must not throw on the unwired optional pin; it falls back.
    rig.engine.play();
    EXPECT_DOUBLE_EQ(**rig.engine.output<double>(id, "out"), -1.0);
}
