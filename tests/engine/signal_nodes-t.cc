#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "engine_rig.h"

using piper_engine_test::EngineRig;

namespace piper_engine_test
{
    std::vector<double> run_generator(std::string const& type, Members const& members, int ticks)
    {
        EngineRig rig;
        auto const gen = rig.add(type, "gen", members);
        EXPECT_TRUE(rig.build());
        auto const* out = rig.engine.output<double>(gen, "out").value_or(nullptr);
        std::vector<double> samples;
        for (int i = 0; i < ticks; ++i)
        {
            rig.engine.play();
            samples.push_back(*out);
        }
        return samples;
    }
}

TEST(Generators, SquareWaveFollowsDuty)
{
    auto const s = piper_engine_test::run_generator("square_wave<double>",
        { { "frequency", "1.0" }, { "amplitude", "2.0" }, { "duty", "0.25" }, { "dt", "0.125" } }, 9);
    std::vector<double> const expected{ 2.0, 2.0, -2.0, -2.0, -2.0, -2.0, -2.0, -2.0, 2.0 };
    EXPECT_EQ(s, expected);
}

TEST(Generators, TriangleWaveInPhaseWithSine)
{
    auto const s = piper_engine_test::run_generator("triangle_wave<double>",
        { { "frequency", "1.0" }, { "dt", "0.125" } }, 9);
    std::vector<double> const expected{ 0.0, 0.5, 1.0, 0.5, 0.0, -0.5, -1.0, -0.5, 0.0 };
    ASSERT_EQ(s.size(), expected.size());
    for (std::size_t i = 0; i < s.size(); ++i)
    {
        EXPECT_NEAR(s[i], expected[i], 1e-12) << "tick " << i;
    }
}

TEST(Generators, CyclicErrorRampsThroughRatio)
{
    auto const s = piper_engine_test::run_generator("cyclic_error<double>",
        { { "speed", "1.0" }, { "ratio", "2.0" }, { "amplitude_1", "0.0" }, { "dt", "0.125" } }, 5);
    ASSERT_EQ(s.size(), 5u);
    for (std::size_t i = 0; i < s.size(); ++i)
    {
        EXPECT_NEAR(s[i], std::numbers::pi * 0.125 * static_cast<double>(i), 1e-12) << "tick " << i;
    }
}

TEST(Generators, CyclicErrorAddsHarmonicsOfInputAngle)
{
    auto const s = piper_engine_test::run_generator("cyclic_error<double>",
        { { "order_1", "2.0" }, { "amplitude_1", "0.1" },
          { "order_2", "1.0" }, { "amplitude_2", "0.05" }, { "phase_2", "1.5707963267948966" },
          { "dt", "0.125" } }, 2);
    ASSERT_EQ(s.size(), 2u);
    EXPECT_NEAR(s[0], 0.05, 1e-12);
    EXPECT_NEAR(s[1], std::numbers::pi / 4.0 + 0.1 + 0.05 * std::cos(std::numbers::pi / 4.0), 1e-12);
}

TEST(Generators, CyclicErrorWrapsToOneTurn)
{
    auto const s = piper_engine_test::run_generator("cyclic_error<double>",
        { { "amplitude_1", "0.0" }, { "wrap", "true" }, { "dt", "0.25" } }, 6);
    std::vector<double> const expected{ 0.0, 0.5, 1.0, 1.5, 0.0, 0.5 };
    ASSERT_EQ(s.size(), expected.size());
    for (std::size_t i = 0; i < s.size(); ++i)
    {
        EXPECT_NEAR(s[i], expected[i] * std::numbers::pi, 1e-12) << "tick " << i;
    }
}

TEST(Quantize, RoundsToNearestStep)
{
    EngineRig rig;
    auto const in = rig.add("external_input<double>", "in", { { "value", "in" } });
    auto const q  = rig.add("quantize<double>", "q", { { "step", "0.1" } });
    rig.link({ in, "out" }, { q, "in" });
    auto const rounded = [&](double value)
    {
        **rig.engine.input<double>("in") = value;
        rig.engine.play();
        return **rig.engine.output<double>(q, "out");
    };

    ASSERT_TRUE(rig.build());
    EXPECT_NEAR(rounded(0.26),  0.3,  1e-12);
    EXPECT_NEAR(rounded(-0.24), -0.2, 1e-12);

    rig.graph.set_attr_value(q, "step", "0.0");
    ASSERT_TRUE(rig.build());
    EXPECT_DOUBLE_EQ(rounded(0.26), 0.26);
}

TEST(SignalsExample, RunsInTheEngine)
{
    EngineRig rig;
    ASSERT_TRUE(rig.load("signals/signals.piper"));
    ASSERT_TRUE(rig.build());

    // Over one 2 s period: the generators reach their amplitude, and the gear
    // error stays within its harmonics plus half an encoder count.
    std::vector<std::pair<char const*, double>> const peaks{
        { "probe_sine", 1.0 }, { "probe_square", 1.0 }, { "probe_triangle", 1.0 },
        { "probe_error", 0.0025 + std::numbers::pi / 4096.0 } };
    std::vector<double const*> outputs;
    for (auto const& [name, limit] : peaks)
    {
        outputs.push_back(rig.engine.output<double>(name).value_or(nullptr));
        ASSERT_NE(outputs.back(), nullptr) << name;
    }
    std::vector<double> peak(peaks.size(), 0.0);
    for (int i = 0; i < 2000; ++i)
    {
        rig.engine.play();
        for (std::size_t k = 0; k < outputs.size(); ++k)
        {
            peak[k] = std::max(peak[k], std::abs(*outputs[k]));
        }
    }
    for (std::size_t k = 0; k < peaks.size(); ++k)
    {
        EXPECT_LE(peak[k], peaks[k].second + 1.0e-9) << peaks[k].first;
        EXPECT_GE(peak[k], 0.7 * peaks[k].second) << peaks[k].first;
    }
}
