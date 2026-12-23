#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "piper/graph.h"
#include "piper/node_type.h"
#include "piper/stage.h"

#include "piper/engine/clock.h"
#include "piper/engine/engine.h"
#include "piper/engine/registry.h"
#include "piper/engine/step.h"

using piper::Graph;
using piper::NodeId;
using piper::NodeType;
using piper::Point;
using piper::engine::Engine;
using piper::engine::nanoseconds;
using piper::engine::Step;
using piper::engine::StepRegistry;
using namespace std::chrono_literals;

namespace piper_engine_test
{
    class TimeRecorder final : public Step
    {
    public:
        std::error_code declare_io() override { declared_at = *now(); return {}; }
        std::error_code on_mode_change(piper::engine::HashedString) override { mode_set_at = *now(); return {}; }

        std::error_code compute(piper::engine::HashedString) override
        {
            seen.push_back(*now());
            profiles.emplace_back(current_profile()->name);
            return {};
        }

        nanoseconds              declared_at{};
        nanoseconds              mode_set_at{};
        std::vector<nanoseconds> seen;
        std::vector<std::string> profiles;
    };

    // Two recorders, one per stage.
    struct ClockRig
    {
        Graph        graph;
        StepRegistry steps;
        Engine       engine;
        NodeId       first_id{piper::invalid_node_id};
        NodeId       second_id{piper::invalid_node_id};

        ClockRig()
        {
            graph.add_stage(piper::Stage{ "first",  0xFFFFFFFFu });
            graph.add_stage(piper::Stage{ "second", 0xFFFFFFFFu });
            NodeType nt;
            nt.type     = "time_recorder";
            nt.category = "test";
            first_id  = graph.add_node(nt, "a", "first",  Point{ 0.0f, 0.0f });
            second_id = graph.add_node(nt, "b", "second", Point{ 1.0f, 0.0f });
            steps.add("time_recorder", [] { return std::make_shared<TimeRecorder>(); });
        }

        void build()
        {
            ASSERT_TRUE(engine.build(graph, steps).ok);
        }

        TimeRecorder const& recorder(NodeId id)
        {
            return dynamic_cast<TimeRecorder&>(*engine.step_for(id));
        }

        std::vector<nanoseconds> const& seen(NodeId id)
        {
            return recorder(id).seen;
        }
    };
}

TEST(EngineClock, PlayReadsTheClockOnce)
{
    piper_engine_test::ClockRig rig;
    int reads = 0;
    rig.engine.set_clock([&reads] { ++reads; return nanoseconds{ reads * 1ms }; });
    rig.build();
    reads = 0;

    rig.engine.play();
    EXPECT_EQ(reads, 1);
    EXPECT_EQ(rig.engine.now(), 1ms);
    EXPECT_EQ(rig.seen(rig.first_id),  std::vector<nanoseconds>{ 1ms });
    EXPECT_EQ(rig.seen(rig.second_id), std::vector<nanoseconds>{ 1ms });
}

TEST(EngineClock, TickReadsTheClockOncePerKnownStage)
{
    piper_engine_test::ClockRig rig;
    int reads = 0;
    rig.engine.set_clock([&reads] { ++reads; return nanoseconds{ reads * 1ms }; });
    rig.build();
    reads = 0;

    rig.engine.tick("first");
    rig.engine.tick("second");
    EXPECT_EQ(rig.engine.tick("no_such_stage"), std::errc::no_such_file_or_directory);
    EXPECT_EQ(reads, 2);
    EXPECT_EQ(rig.seen(rig.first_id),  std::vector<nanoseconds>{ 1ms });
    EXPECT_EQ(rig.seen(rig.second_id), std::vector<nanoseconds>{ 2ms });
}

TEST(EngineClock, ClockSurvivesRebuild)
{
    piper_engine_test::ClockRig rig;
    nanoseconds time{ 42s };
    rig.engine.set_clock([&time] { return time; });
    rig.build();
    rig.engine.play();

    time = 43s;
    rig.build();
    rig.engine.play();
    EXPECT_EQ(rig.engine.now(), 43s);
    EXPECT_EQ(rig.seen(rig.first_id), std::vector<nanoseconds>{ 43s });
}

TEST(EngineClock, BuildReadsTheClockOnce)
{
    piper_engine_test::ClockRig rig;
    int reads = 0;
    rig.engine.set_clock([&reads] { ++reads; return nanoseconds{ reads * 1s }; });

    rig.build();
    EXPECT_EQ(reads, 1);
    EXPECT_EQ(rig.engine.now(), 1s);
    EXPECT_EQ(rig.recorder(rig.first_id).declared_at,  1s);
    EXPECT_EQ(rig.recorder(rig.first_id).mode_set_at,  1s);
    EXPECT_EQ(rig.recorder(rig.second_id).mode_set_at, 1s);

    rig.engine.play();
    rig.build();
    EXPECT_EQ(reads, 3);
    EXPECT_EQ(rig.recorder(rig.first_id).declared_at, 3s);
    EXPECT_EQ(rig.recorder(rig.first_id).mode_set_at, 3s);
}

TEST(EngineClock, MovedEngineKeepsItsClockAndProfile)
{
    piper_engine_test::ClockRig rig;
    auto source = std::make_unique<Engine>();
    source->set_clock([] { return nanoseconds{ 7s }; });
    ASSERT_TRUE(source->build(rig.graph, rig.steps).ok);

    Engine moved{ std::move(*source) };
    source.reset();
    moved.play();

    auto const& recorder = dynamic_cast<piper_engine_test::TimeRecorder&>(*moved.step_for(rig.first_id));
    EXPECT_EQ(moved.now(), 7s);
    EXPECT_EQ(recorder.seen, std::vector<nanoseconds>{ 7s });
    EXPECT_EQ(recorder.profiles, std::vector<std::string>{ "default" });

    Engine assigned;
    assigned = std::move(moved);
    assigned.play();
    EXPECT_EQ(recorder.seen.size(), 2u);
    EXPECT_EQ(recorder.profiles.back(), "default");
}

TEST(EngineClock, DefaultsToMonotonicClock)
{
    piper_engine_test::ClockRig rig;
    rig.build();

    auto const before = piper::engine::monotonic_now();
    rig.engine.play();
    EXPECT_GE(rig.engine.now(), before);
    EXPECT_LE(rig.engine.now(), piper::engine::monotonic_now());
}

TEST(EngineClock, ClocksReturnNanosecondsSinceTheirEpoch)
{
    auto const wall = piper::engine::since_unix_epoch();
    EXPECT_GT(wall, nanoseconds{ 1'700'000'000s });
    EXPECT_GT(piper::engine::monotonic_now(), 0ns);
}
