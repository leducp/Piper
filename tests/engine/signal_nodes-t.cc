#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <numbers>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "piper/builtin_nodes.h"
#include "piper/graph.h"
#include "piper/registry.h"
#include "piper/serialize_v2.h"
#include "piper/stage.h"

#include "piper/engine/builtin_steps.h"
#include "piper/engine/engine.h"
#include "piper/engine/registry.h"

using piper::Graph;
using piper::NodeRegistry;
using piper::PinRef;
using piper::Point;
using piper::engine::Engine;
using piper::engine::StepRegistry;

namespace piper_engine_test
{
    std::vector<double> run_generator(char const* type, std::vector<std::pair<char const*, char const*>> const& members,
                                      int ticks)
    {
        NodeRegistry nodes;
        piper::register_builtin_nodes(nodes);
        StepRegistry steps;
        piper::engine::register_builtin_steps(steps);

        Graph g;
        g.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });
        auto const gen = g.add_node(*nodes.find(type), "gen", "control", Point{ 0.0f, 0.0f });
        for (auto const& [name, value] : members)
        {
            g.set_attr_value(gen, name, value);
        }
        auto const probe = g.add_node(*nodes.find("external_output<double>"), "probe", "control", Point{ 1.0f, 0.0f });
        g.set_attr_value(probe, "value", "out");
        EXPECT_TRUE(g.add_link(PinRef{ gen, "out" }, PinRef{ probe, "in" }, "double"));

        Engine e;
        EXPECT_TRUE(e.build(g, steps).ok);
        auto const* out = e.output<double>("out").value_or(nullptr);
        std::vector<double> samples;
        for (int i = 0; i < ticks; ++i)
        {
            e.play();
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
    NodeRegistry nodes;
    piper::register_builtin_nodes(nodes);
    StepRegistry steps;
    piper::engine::register_builtin_steps(steps);

    Graph g;
    g.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });
    auto const in = g.add_node(*nodes.find("external_input<double>"), "in", "control", Point{ 0.0f, 0.0f });
    g.set_attr_value(in, "value", "in");
    auto const q = g.add_node(*nodes.find("quantize<double>"), "q", "control", Point{ 1.0f, 0.0f });
    g.set_attr_value(q, "step", "0.1");
    auto const probe = g.add_node(*nodes.find("external_output<double>"), "probe", "control", Point{ 2.0f, 0.0f });
    g.set_attr_value(probe, "value", "out");
    EXPECT_TRUE(g.add_link(PinRef{ in, "out" }, PinRef{ q, "in" }, "double"));
    EXPECT_TRUE(g.add_link(PinRef{ q, "out" }, PinRef{ probe, "in" }, "double"));

    Engine e;
    ASSERT_TRUE(e.build(g, steps).ok);
    double* value = e.input<double>("in").value_or(nullptr);
    auto const* out = e.output<double>("out").value_or(nullptr);
    ASSERT_NE(value, nullptr);
    ASSERT_NE(out, nullptr);

    *value = 0.26;
    e.play();
    EXPECT_NEAR(*out, 0.3, 1e-12);
    *value = -0.24;
    e.play();
    EXPECT_NEAR(*out, -0.2, 1e-12);

    g.set_attr_value(q, "step", "0.0");
    ASSERT_TRUE(e.build(g, steps).ok);
    value = e.input<double>("in").value_or(nullptr);
    out   = e.output<double>("out").value_or(nullptr);
    *value = 0.26;
    e.play();
    EXPECT_DOUBLE_EQ(*out, 0.26);
}

TEST(SignalsExample, RunsInTheEngine)
{
    std::string const path = std::string{ PIPER_SOURCE_DIR } + "/examples/signals/signals.piper";
    std::ifstream in(path);
    ASSERT_TRUE(in) << path;
    std::ostringstream text;
    text << in.rdbuf();

    NodeRegistry nodes;
    piper::register_builtin_nodes(nodes);
    StepRegistry steps;
    piper::engine::register_builtin_steps(steps);
    auto const loaded = piper::v2::deserialize(text.str(), nodes);
    Engine e;
    ASSERT_TRUE(e.build(loaded.graph, steps).ok);

    // Over one 2 s period: the generators reach their amplitude, and the gear
    // error stays within its harmonics plus half an encoder count.
    std::vector<std::pair<char const*, double>> const peaks{
        { "probe_sine", 1.0 }, { "probe_square", 1.0 }, { "probe_triangle", 1.0 },
        { "probe_error", 0.0025 + std::numbers::pi / 4096.0 } };
    std::vector<double const*> outputs;
    for (auto const& [name, limit] : peaks)
    {
        outputs.push_back(e.output<double>(name).value_or(nullptr));
        ASSERT_NE(outputs.back(), nullptr) << name;
    }
    std::vector<double> peak(peaks.size(), 0.0);
    for (int i = 0; i < 2000; ++i)
    {
        e.play();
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
