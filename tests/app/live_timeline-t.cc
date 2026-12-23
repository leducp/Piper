#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <vector>

#include "piper/app/live_timeline.h"

using std::chrono::nanoseconds;
using piper::studio::LiveTimeline;
using piper::studio::StageTiming;
using namespace std::chrono_literals;

namespace piper_app_test
{
    std::vector<uint64_t> firing_ticks(LiveTimeline& timeline, char const* stage, uint64_t count)
    {
        std::vector<uint64_t> fired;
        for (uint64_t i = 0; i < count; ++i)
        {
            timeline.advance();
            if (timeline.fires(stage))
            {
                fired.push_back(timeline.ticks());
            }
        }
        return fired;
    }
}

using piper_app_test::firing_ticks;

TEST(LiveTimeline, DueTicksFollowTheWallClock)
{
    LiveTimeline timeline{ 1 };
    timeline.set_tick_period(1ms, 0ns);
    timeline.restart(10ms);

    EXPECT_EQ(timeline.due_ticks(10ms), 0u);
    EXPECT_EQ(timeline.due_ticks(10ms + 999us), 0u);
    EXPECT_EQ(timeline.due_ticks(11ms), 1u);
    timeline.advance();
    EXPECT_EQ(timeline.time(), 1ms);
    EXPECT_EQ(timeline.due_ticks(11ms), 0u);
    EXPECT_EQ(timeline.due_ticks(13ms + 500us), 2u);
}

TEST(LiveTimeline, CatchUpIsCappedAndTimeSlips)
{
    LiveTimeline timeline{ 1 };
    timeline.set_tick_period(1ms, 0ns);
    timeline.restart(0ns);

    uint64_t const due = timeline.due_ticks(1s);
    EXPECT_EQ(due, 100u);
    for (uint64_t i = 0; i < due; ++i)
    {
        timeline.advance();
    }
    EXPECT_EQ(timeline.time(), LiveTimeline::max_catch_up);
    EXPECT_EQ(timeline.due_ticks(1s), 0u);
    EXPECT_EQ(timeline.due_ticks(1s + 1ms), 1u);
}

TEST(LiveTimeline, PeriodChangeKeepsTime)
{
    LiveTimeline timeline{ 1 };
    timeline.set_tick_period(1ms, 0ns);
    timeline.restart(0ns);
    ASSERT_EQ(timeline.due_ticks(5ms), 5u);
    for (int i = 0; i < 5; ++i)
    {
        timeline.advance();
    }

    timeline.set_tick_period(2ms, 5ms);
    EXPECT_EQ(timeline.time(), 5ms);
    EXPECT_EQ(timeline.due_ticks(6ms), 0u);
    EXPECT_EQ(timeline.due_ticks(7ms), 1u);
    timeline.advance();
    EXPECT_EQ(timeline.time(), 7ms);
}

TEST(LiveTimeline, RestartRewindsTimeAndKeepsTimings)
{
    LiveTimeline timeline{ 1 };
    timeline.set_timing("slow", StageTiming{ 3, 0 });
    timeline.restart(0ns);
    firing_ticks(timeline, "slow", 7);

    timeline.restart(1s);
    EXPECT_EQ(timeline.time(), 0ns);
    EXPECT_EQ(timeline.ticks(), 0u);
    EXPECT_EQ(timeline.timing("slow").period, 3);
    EXPECT_EQ(firing_ticks(timeline, "slow", 7), (std::vector<uint64_t>{ 1, 4, 7 }));
}

TEST(LiveTimeline, UnknownStageFiresEveryTick)
{
    LiveTimeline timeline{ 1 };
    timeline.restart(0ns);
    EXPECT_EQ(timeline.timing("fast").period, 1);
    EXPECT_EQ(firing_ticks(timeline, "fast", 4), (std::vector<uint64_t>{ 1, 2, 3, 4 }));
}

TEST(LiveTimeline, EveryNTicksWithoutJitter)
{
    LiveTimeline timeline{ 1 };
    timeline.set_timing("sample", StageTiming{ 4, 0 });
    timeline.restart(0ns);
    EXPECT_EQ(firing_ticks(timeline, "sample", 20), (std::vector<uint64_t>{ 1, 5, 9, 13, 17 }));
}

TEST(LiveTimeline, InvalidTimingIsClamped)
{
    LiveTimeline timeline{ 1 };
    timeline.set_timing("s", StageTiming{ 0, -2 });
    EXPECT_EQ(timeline.timing("s").period, 1);
    EXPECT_EQ(timeline.timing("s").jitter, 0);
}

TEST(LiveTimeline, JitterStaysWithinTheWindowAroundTheGrid)
{
    constexpr int period = 10;
    constexpr int jitter = 3;
    LiveTimeline timeline{ 42 };
    timeline.set_timing("sample", StageTiming{ period, jitter });
    timeline.restart(0ns);

    std::vector<uint64_t> const fired = firing_ticks(timeline, "sample", 10'000);
    ASSERT_GE(fired.size(), 999u);
    ASSERT_LE(fired.size(), 1001u);
    EXPECT_EQ(fired[0], 1u);

    bool early = false;
    bool late  = false;
    for (std::size_t k = 1; k < fired.size(); ++k)
    {
        int64_t const nominal = 1 + static_cast<int64_t>(k) * period;
        int64_t const offset  = static_cast<int64_t>(fired[k]) - nominal;
        EXPECT_LE(offset,  jitter) << "run " << k;
        EXPECT_GE(offset, -jitter) << "run " << k;
        if (offset < 0) { early = true; }
        if (offset > 0) { late  = true; }
    }
    EXPECT_TRUE(early);
    EXPECT_TRUE(late);
}

TEST(LiveTimeline, JitterNeverFiresTwiceOnOneTick)
{
    LiveTimeline timeline{ 3 };
    timeline.set_timing("wide", StageTiming{ 2, 5 });
    timeline.restart(0ns);
    std::vector<uint64_t> const fired = firing_ticks(timeline, "wide", 1'000);
    for (std::size_t k = 1; k < fired.size(); ++k)
    {
        EXPECT_LT(fired[k - 1], fired[k]);
    }
}

TEST(LiveTimeline, WideJitterDoesNotDriftFromTheGrid)
{
    for (StageTiming const timing : { StageTiming{ 2, 5 }, StageTiming{ 3, 3 }, StageTiming{ 1, 4 } })
    {
        LiveTimeline timeline{ 11 };
        timeline.set_timing("wide", timing);
        timeline.restart(0ns);

        constexpr uint64_t ticks = 30'000;
        std::vector<uint64_t> const fired = firing_ticks(timeline, "wide", ticks);
        uint64_t const period = static_cast<uint64_t>(timing.period);
        uint64_t const jitter = static_cast<uint64_t>(timing.jitter);
        ASSERT_GE(fired.size(), (ticks - 1 - jitter) / period + 1);
        ASSERT_LE(fired.size(), (ticks - 1 + jitter) / period + 1);
        for (std::size_t k = 1; k < fired.size(); ++k)
        {
            int64_t const nominal = 1 + static_cast<int64_t>(k) * timing.period;
            int64_t const offset  = static_cast<int64_t>(fired[k]) - nominal;
            ASSERT_LE(offset,  timing.jitter) << "period " << timing.period << ", run " << k;
            ASSERT_GE(offset, -timing.jitter) << "period " << timing.period << ", run " << k;
            ASSERT_LT(fired[k - 1], fired[k]);
        }
    }
}

TEST(LiveTimeline, SeedMakesTheScheduleReproducible)
{
    auto const schedule = [](uint32_t seed)
    {
        LiveTimeline timeline{ seed };
        timeline.set_timing("sample", StageTiming{ 20, 3 });
        timeline.restart(0ns);
        return firing_ticks(timeline, "sample", 2'000);
    };
    EXPECT_EQ(schedule(7), schedule(7));
    EXPECT_NE(schedule(7), schedule(8));
}

TEST(LiveTimeline, NewPeriodReschedulesTheNextRun)
{
    LiveTimeline timeline{ 1 };
    timeline.set_timing("s", StageTiming{ 5000, 0 });
    timeline.restart(0ns);
    EXPECT_EQ(firing_ticks(timeline, "s", 12), (std::vector<uint64_t>{ 1 }));
    timeline.set_timing("s", StageTiming{ 2, 0 });
    EXPECT_EQ(firing_ticks(timeline, "s", 5), (std::vector<uint64_t>{ 13, 15, 17 }));
    // Longer: counted from the last run.
    timeline.set_timing("s", StageTiming{ 10, 0 });
    EXPECT_EQ(firing_ticks(timeline, "s", 20), (std::vector<uint64_t>{ 27, 37 }));
}

TEST(LiveTimeline, ReportsTheMeasuredRateOnlyWhenBehind)
{
    LiveTimeline timeline{ 1 };
    timeline.restart(0ns);
    auto const run = [&](nanoseconds from, nanoseconds to, nanoseconds frame)
    {
        for (nanoseconds wall = from + frame; wall <= to; wall += frame)
        {
            for (uint64_t n = timeline.due_ticks(wall); n > 0; --n)
            {
                timeline.advance();
            }
        }
    };
    run(0s, 2s, 16ms);
    EXPECT_FALSE(timeline.lagging_hz().has_value());
    // 100 ms of every 250 ms frame is kept.
    run(2s, 5s, 250ms);
    ASSERT_TRUE(timeline.lagging_hz().has_value());
    EXPECT_NEAR(*timeline.lagging_hz(), 400.0, 20.0);
    run(5s, 8s, 16ms);
    EXPECT_FALSE(timeline.lagging_hz().has_value());
}

TEST(LiveTimeline, PauseHoldsTimeAndStepsOneTick)
{
    LiveTimeline timeline{ 1 };
    timeline.set_tick_period(1ms, 0ns);
    timeline.restart(0ns);
    timeline.step();
    ASSERT_EQ(timeline.due_ticks(1ms), 1u);
    timeline.advance();

    timeline.set_paused(true, 1ms);
    EXPECT_EQ(timeline.due_ticks(10s), 0u);
    timeline.step();
    EXPECT_EQ(timeline.due_ticks(10s), 1u);
    timeline.advance();
    EXPECT_EQ(timeline.due_ticks(10s), 0u);
    timeline.set_tick_period(2ms, 11s);
    timeline.restart(12s);
    EXPECT_TRUE(timeline.paused());
    EXPECT_EQ(timeline.due_ticks(13s), 0u);

    timeline.set_paused(false, 20s);
    EXPECT_EQ(timeline.time(), 0ns);
    EXPECT_EQ(timeline.due_ticks(20s), 0u);
    EXPECT_EQ(timeline.due_ticks(20s + 2ms), 1u);
    EXPECT_FALSE(timeline.lagging_hz().has_value());
}

TEST(LiveTimeline, ListsTheTimingsSetAndClampsTheTick)
{
    LiveTimeline timeline{ 1 };
    timeline.set_timing("slow", StageTiming{ 20, 3 });
    timeline.set_timing("control", StageTiming{ 5, 0 });
    timeline.set_timing("control", StageTiming{});
    std::map<std::string, StageTiming> const expected{ { "slow", StageTiming{ 20, 3 } } };
    EXPECT_EQ(timeline.timings(), expected);

    timeline.set_tick_period(1ns, 0ns);
    EXPECT_EQ(timeline.tick_period(), LiveTimeline::min_tick);
    timeline.set_tick_period(1min, 0ns);
    EXPECT_EQ(timeline.tick_period(), LiveTimeline::max_tick);
}
