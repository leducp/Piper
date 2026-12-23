#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <map>
#include <numbers>
#include <string>
#include <vector>

#include "piper/engine/clock.h"

#include "engine_rig.h"

using piper::NodeId;
using piper::engine::nanoseconds;
using namespace std::chrono_literals;

namespace piper_engine_test
{
    // On a simulated clock.
    struct ClockedRig : EngineRig
    {
        ClockedRig(std::vector<std::string> const& stages = {}) : EngineRig(stages)
        {
            engine.set_clock([this] { return clock; });
        }

        nanoseconds clock{0};
    };

    // [sample] value, stamp  ->  [control] alpha_beta (in/stamp staged on sample) -> out
    struct MultiRateRig : ClockedRig
    {
        NodeId        in_value{piper::invalid_node_id};
        NodeId        tracker{piper::invalid_node_id};
        double*       value{nullptr};
        int64_t*      stamp{nullptr};
        double const* out{nullptr};

        MultiRateRig(bool stamped, std::string const& alpha, std::string const& beta)
            : ClockedRig({ "sample", "control" })
        {
            in_value = add("external_input<double>", "value", { { "value", "value" } });
            auto const in_stamp = add("external_input<int64_t>", "stamp", { { "value", "stamp" } });
            tracker = add("alpha_beta<double>", "tracker", { { "alpha", alpha }, { "beta", beta } }, "control");
            graph.set_attr_stages(tracker, "in", { "sample" });
            link({ in_value, "out" }, { tracker, "in" });
            if (stamped)
            {
                graph.set_attr_stages(tracker, "stamp", { "sample" });
                link({ in_stamp, "out" }, { tracker, "stamp" });
            }
            auto const probe = add("external_output<double>", "probe", { { "value", "out" } }, "control");
            link({ tracker, "out" }, { probe, "in" });
        }

        void start()
        {
            ASSERT_TRUE(build());
            value = engine.input<double>("value").value_or(nullptr);
            stamp = engine.input<int64_t>("stamp").value_or(nullptr);
            out   = engine.output<double>("out").value_or(nullptr);
            ASSERT_NE(value, nullptr);
            ASSERT_NE(stamp, nullptr);
            ASSERT_NE(out,   nullptr);
        }

        void sample(nanoseconds t, double v, nanoseconds acquired)
        {
            clock  = t;
            *value = v;
            *stamp = acquired.count();
            engine.tick("sample");
        }

        double control(nanoseconds t)
        {
            clock = t;
            engine.tick("control");
            return *out;
        }
    };
}

TEST(AlphaBeta, FirstOrderHoldOnReceptionTime)
{
    piper_engine_test::MultiRateRig rig(false, "1.0", "1.0");
    rig.start();

    rig.sample(0ms, 0.0, 0ms);
    EXPECT_DOUBLE_EQ(rig.control(10ms), 0.0);

    rig.sample(20ms, 2.0, 0ms);
    EXPECT_DOUBLE_EQ(rig.control(25ms), 2.5);

    // A control tick reads no sample, even if the host changed the value.
    *rig.value = 50.0;
    EXPECT_DOUBLE_EQ(rig.control(30ms), 3.0);
}

TEST(AlphaBeta, FirstOrderHoldOnProducerStamp)
{
    piper_engine_test::MultiRateRig rig(true, "1.0", "1.0");
    rig.start();

    rig.sample(5ms,  0.0, 0ms);
    rig.sample(20ms, 2.0, 10ms);
    EXPECT_DOUBLE_EQ(rig.control(25ms), 5.0);

    // A stamp that does not move forward is ignored.
    rig.sample(30ms, 100.0, 10ms);
    EXPECT_DOUBLE_EQ(rig.control(30ms), 6.0);
}

TEST(AlphaBeta, GainsBlendPredictionAndMeasurement)
{
    piper_engine_test::MultiRateRig rig(false, "0.5", "0.0");
    rig.start();

    rig.sample(0s, 0.0, 0s);
    rig.sample(1s, 1.0, 0s);
    EXPECT_DOUBLE_EQ(rig.control(1s), 0.5);
    EXPECT_DOUBLE_EQ(rig.control(2s), 0.5);
}

TEST(AlphaBeta, SingleStageCorrectsThenOutputsEachTick)
{
    piper_engine_test::MultiRateRig rig(false, "1.0", "1.0");
    rig.graph.set_attr_stages(rig.tracker, "in", {});
    rig.graph.set_node_stage(rig.in_value, "control");
    rig.start();

    rig.clock = 0ms;
    *rig.value = 3.0;
    rig.engine.tick("control");
    EXPECT_DOUBLE_EQ(*rig.out, 3.0);

    rig.clock = 100ms;
    *rig.value = 4.0;
    rig.engine.tick("control");
    EXPECT_DOUBLE_EQ(*rig.out, 4.0);
}

TEST(MultiRateExample, ExtrapolatingFromTheStampBeatsHolding)
{
    piper_engine_test::ClockedRig run;
    ASSERT_TRUE(run.load("multi_rate_demo/multi_rate_demo.piper"));
    ASSERT_TRUE(run.build());
    double*  value = run.engine.input<double>("sensor_value").value_or(nullptr);
    int64_t* stamp = run.engine.input<int64_t>("sensor_stamp").value_or(nullptr);
    ASSERT_NE(value, nullptr);
    ASSERT_NE(stamp, nullptr);

    auto const truth = [](nanoseconds t)
    {
        return std::sin(std::numbers::pi * piper::engine::seconds_f(t).count());
    };
    // Sampled every 20 ms, delivered 8 ms later.
    std::map<std::string, double> squares;
    for (int i = 0; i < 2000; ++i)
    {
        run.clock = 1ms * i;
        if (i % 20 == 8)
        {
            nanoseconds const acquired = run.clock - 8ms;
            *value = truth(acquired);
            *stamp = acquired.count();
            run.engine.tick("sample");
        }
        run.engine.tick("control");
        if (i < 100)
        {
            continue;
        }
        for (char const* name : { "probe_zoh", "probe_foh_stamp", "probe_foh_reception", "probe_tracker" })
        {
            double const* out = run.engine.output<double>(name).value_or(nullptr);
            ASSERT_NE(out, nullptr) << name;
            squares[name] += std::pow(*out - truth(run.clock), 2);
        }
    }
    EXPECT_LT(squares["probe_foh_stamp"], 0.1 * squares["probe_zoh"]);
    EXPECT_LT(squares["probe_foh_stamp"], squares["probe_foh_reception"]);
    EXPECT_LT(squares["probe_tracker"], squares["probe_zoh"]);
}

TEST(MultiRateExample, StudioGraphRunsInEveryProfile)
{
    piper_engine_test::ClockedRig run;
    ASSERT_TRUE(run.load("multi_rate_demo/multi_rate_studio.piper"));
    ASSERT_TRUE(run.build());

    std::map<std::string, std::map<std::string, double>> squares;
    for (char const* profile : { "sine", "square", "strain_wave" })
    {
        ASSERT_FALSE(run.engine.set_profile(profile)) << profile;
        for (int i = 0; i < 4000; ++i)
        {
            run.clock += 1ms;
            if (i % 20 == 0)
            {
                run.engine.tick("sample");
            }
            run.engine.tick("control");
            // The trackers settle after a change of source.
            if (i < 200)
            {
                continue;
            }
            for (char const* name : { "zoh", "foh", "tracker" })
            {
                double const* error = run.engine.output<double>("probe_" + std::string{ name } + "_error").value_or(nullptr);
                ASSERT_NE(error, nullptr) << name;
                squares[profile][name] += *error * *error;
            }
        }
    }
    // What the README claims for each source.
    EXPECT_LT(squares["sine"]["tracker"],    squares["sine"]["zoh"]);
    EXPECT_LT(squares["square"]["zoh"],      squares["square"]["foh"]);
    EXPECT_LT(squares["strain_wave"]["foh"], squares["strain_wave"]["zoh"]);
}
