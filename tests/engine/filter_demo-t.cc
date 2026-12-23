#include <algorithm>
#include <cmath>

#include "engine_rig.h"

TEST(FilterExample, KeepsTheSignalAndRemovesTheNoise)
{
    piper_engine_test::EngineRig rig;
    ASSERT_TRUE(rig.load("filter_demo/filter_demo.piper"));
    ASSERT_TRUE(rig.build());

    auto const* raw      = rig.engine.output<float>("probe_raw").value_or(nullptr);
    auto const* filtered = rig.engine.output<float>("probe_filtered").value_or(nullptr);
    ASSERT_NE(raw,      nullptr);
    ASSERT_NE(filtered, nullptr);

    // One period of a 1 Hz and a 100 Hz sine, both of amplitude 1.
    float raw_peak      = 0.0f;
    float filtered_peak = 0.0f;
    for (int i = 0; i < 1000; ++i)
    {
        ASSERT_FALSE(rig.engine.play());
        ASSERT_TRUE(std::isfinite(*filtered));
        raw_peak      = std::max(raw_peak,      std::abs(*raw));
        filtered_peak = std::max(filtered_peak, std::abs(*filtered));
    }
    EXPECT_NEAR(raw_peak,      2.0f, 0.1f);
    EXPECT_NEAR(filtered_peak, 1.1f, 0.05f);
}
